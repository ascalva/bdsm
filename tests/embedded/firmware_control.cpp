// Bare-metal smoke program for the Cortex-M7 compile job: the MIDI control layer (M3 I2) on
// a static instance, fed complete MIDI messages as a UART driver would deliver them, with a
// sink that keeps what the physics would consume. CI never runs it; it proves the control
// layer builds with -fno-exceptions -fno-rtti and no heap, and gives its own size report
// (bdsm_firmware_smoke stays the one-string report).
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/control/control_spec.hpp"

namespace {

struct FirmwareSink : bdsm::ControlSink {
  double speed_sum = 0.0;
  double engagement_sum = 0.0;
  void on_throw(const bdsm::HammerThrow& t) noexcept { speed_sum += t.speed_mps; }
  void on_tick(const bdsm::ControlFrame& f) noexcept {
    for (int d = 0; d < f.num_dampers; ++d) engagement_sum += f.engagement[d];
  }
};

bdsm::ControlLayer g_control;
FirmwareSink g_sink;
bdsm::TimedMidi g_events[4];
volatile double g_sink_value = 0.0;

void message(bdsm::TimedMidi& m, int offset, int b0, int b1, int b2) {
  m.offset = offset;
  m.size = 3;
  m.bytes[0] = static_cast<std::uint8_t>(b0);
  m.bytes[1] = static_cast<std::uint8_t>(b1);
  m.bytes[2] = static_cast<std::uint8_t>(b2);
}

}  // namespace

int main() {
  if (g_control.configure(bdsm::piano_control_spec(), 48000.0) != bdsm::Status::ok) return 1;
  for (int block = 0; block < 1000; ++block) {
    const int key = 21 + block % 88;
    message(g_events[0], 0, 0xB0, 88, block % 128);
    message(g_events[1], 3, 0x90, key, 1 + block % 127);
    message(g_events[2], 17, 0xB0, 64, block % 128);
    message(g_events[3], 40, 0x80, 21 + (block + 76) % 88, 64);
    g_control.process(g_events, 4, 48, g_sink);
  }
  g_sink_value = g_sink.speed_sum + g_sink.engagement_sum;
  return 0;
}
