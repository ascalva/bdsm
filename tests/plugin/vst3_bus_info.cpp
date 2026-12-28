// The built VST3 as a host sees it (spec map B28): loads the bundle through its module entry
// point and the VST3 SDK's interfaces, with no JUCE, and checks the audio buses the component
// declares. Input bus 0 is the stereo sidechain: an auxiliary bus (kAux, the SDK's sidechain
// type; kMain would make it the instrument's main input), off until the host turns it on.
// Output bus 0 is the main stereo output, on; the four behind it, which have the microphones by
// themselves, are stereo and off. They are of the type kMain as well: an instrument's outputs all
// are, for hosts that look for no others. Exit status 0 when all of that holds.
//
//   vst3_bus_info <bundle.vst3> <its binary>     (macOS: the binary is in Contents/MacOS)
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <string>

#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"

namespace Steinberg::Vst {
DEF_CLASS_IID(IComponent)
}  // namespace Steinberg::Vst

namespace {

namespace vst = Steinberg::Vst;

int failures = 0;

void expect(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
  if (!ok) ++failures;
}

std::string name_of(const vst::BusInfo& info) {
  std::string s;
  for (int k = 0; k < 128 && info.name[k] != 0; ++k) s.push_back(static_cast<char>(info.name[k]));
  return s;
}

void check_buses(vst::IComponent& component) {
  vst::BusInfo in{};
  vst::BusInfo out{};
  expect(component.getBusCount(vst::kAudio, vst::kInput) == 1, "one audio input bus");
  expect(component.getBusCount(vst::kAudio, vst::kOutput) == 5, "five audio output buses");
  expect(component.getBusInfo(vst::kAudio, vst::kInput, 0, in) == Steinberg::kResultOk, "input bus 0 info");
  expect(component.getBusInfo(vst::kAudio, vst::kOutput, 0, out) == Steinberg::kResultOk,
         "output bus 0 info");
  std::printf("input bus 0: '%s', %d channels, busType %d, flags 0x%x\n", name_of(in).c_str(),
              in.channelCount, in.busType, in.flags);
  std::printf("output bus 0: '%s', %d channels, busType %d, flags 0x%x\n", name_of(out).c_str(),
              out.channelCount, out.busType, out.flags);
  expect(name_of(in) == "Sidechain" && in.channelCount == 2, "input bus 0 is the stereo sidechain");
  expect(in.busType == vst::kAux, "input bus 0 is kAux (a sidechain), not kMain");
  expect((in.flags & vst::BusInfo::kDefaultActive) == 0, "input bus 0 is off by default");
  expect(out.busType == vst::kMain && out.channelCount == 2, "output bus 0 is the main stereo output");
  expect((out.flags & vst::BusInfo::kDefaultActive) != 0, "output bus 0 is on by default");
  for (Steinberg::int32 bus = 1; bus < 5; ++bus) {
    vst::BusInfo further{};
    expect(component.getBusInfo(vst::kAudio, vst::kOutput, bus, further) == Steinberg::kResultOk,
           "a further output's info");
    std::printf("output bus %d: '%s', %d channels, busType %d, flags 0x%x\n", static_cast<int>(bus),
                name_of(further).c_str(), further.channelCount, further.busType, further.flags);
    const std::string name = "Output " + std::to_string(2 * bus + 1) + "-" + std::to_string(2 * bus + 2);
    expect(name_of(further) == name && further.channelCount == 2, "it is stereo, named by its channels");
    expect(further.busType == vst::kMain && (further.flags & vst::BusInfo::kDefaultActive) == 0,
           "it is an output of the instrument's, and off by default");
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: vst3_bus_info <bundle.vst3> <its binary>\n");
    return 2;
  }
  const std::string bundle_path = argv[1];
  void* const module = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
  if (module == nullptr) {
    std::fprintf(stderr, "dlopen: %s\n", dlerror());
    return 1;
  }
  using BundleEntry = bool (*)(CFBundleRef);
  using BundleExit = bool (*)();
  using GetFactory = Steinberg::IPluginFactory* (*)();
  const auto entry = reinterpret_cast<BundleEntry>(dlsym(module, "bundleEntry"));
  const auto exit_module = reinterpret_cast<BundleExit>(dlsym(module, "bundleExit"));
  const auto get_factory = reinterpret_cast<GetFactory>(dlsym(module, "GetPluginFactory"));
  CFURLRef url =
      CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(bundle_path.c_str()),
                                              static_cast<CFIndex>(bundle_path.size()), true);
  CFBundleRef bundle = url != nullptr ? CFBundleCreate(nullptr, url) : nullptr;
  if (entry == nullptr || exit_module == nullptr || get_factory == nullptr || bundle == nullptr ||
      !entry(bundle)) {
    std::fprintf(stderr, "not a VST3 bundle, or its bundleEntry failed\n");
    return 1;
  }

  Steinberg::IPluginFactory* const factory = get_factory();
  int components = 0;
  for (Steinberg::int32 i = 0; factory != nullptr && i < factory->countClasses(); ++i) {
    Steinberg::PClassInfo info{};
    if (factory->getClassInfo(i, &info) != Steinberg::kResultOk) continue;
    if (std::strcmp(info.category, kVstAudioEffectClass) != 0) continue;
    vst::IComponent* component = nullptr;
    if (factory->createInstance(info.cid, vst::IComponent::iid, reinterpret_cast<void**>(&component)) !=
            Steinberg::kResultOk ||
        component == nullptr) {
      expect(false, "the audio component is created");
      continue;
    }
    ++components;
    expect(component->initialize(nullptr) == Steinberg::kResultOk, "the component initializes");
    check_buses(*component);
    component->terminate();
    component->release();
  }
  expect(components == 1, "one audio component");
  if (factory != nullptr) factory->release();
  exit_module();
  CFRelease(bundle);
  CFRelease(url);
  return failures == 0 ? 0 : 1;
}
