// -- Tests / JUCE workgroup, macOS: the one call that needs Objective-C++ -----------------------------------
// OBJECT:    juce_workgroup, which wraps a workgroup with JUCE's makeRealAudioWorkgroup, as JUCE's device and
//            Audio Unit code do.
// INVARIANT: compiled as Objective-C++ (tests/plugin/CMakeLists.txt), like JUCE's own modules on a Mac.
// ENFORCED:  structural: compiled as C++ the test program does not link.
// SEE:       juce_audio_basics/native/juce_AudioWorkgroup_mac.h (JUCE's declaration); test_plugin_pool.cpp.
//
// Why a file of its own. To Objective-C++ an os_workgroup_t is a pointer to an Objective-C object, to C++ one
// to a struct. The parameters' types are part of a function's name for the linker, so a C++ caller asks for a
// makeRealAudioWorkgroup that JUCE, compiled as Objective-C++, does not have. The plug-in itself never meets
// this: it gets its workgroups as juce::AudioWorkgroup, which is a plain C++ class to both.

#include "juce_workgroup_mac.hpp"

#include <os/workgroup.h>

#include <juce_audio_basics/native/juce_AudioWorkgroup_mac.h>

namespace bdsm::plugin::test {

juce::AudioWorkgroup juce_workgroup(void* workgroup) {
  return juce::makeRealAudioWorkgroup(static_cast<os_workgroup_t>(workgroup));
}

}  // namespace bdsm::plugin::test
