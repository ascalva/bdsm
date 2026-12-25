// Catch2's session inside a JUCE initialiser: host parameters, state and the editor need
// JUCE's message manager.
#include <algorithm>
#include <cstdlib>
#include <cstring>

#include <catch2/catch_session.hpp>
#include <juce_events/juce_events.h>

int main(int argc, char* argv[]) {
  // The thread settings of whoever runs the tests are not the tests' own. Only the hidden run for the
  // report's checker is made of them (test_plugin_pool.cpp, "[.pool-report]").
  const bool for_the_checker = std::any_of(
      argv, argv + argc, [](const char* arg) { return std::strstr(arg, "pool-report") != nullptr; });
  if (!for_the_checker) {
    for (const char* name : {"BDSM_PIANO_THREADS", "BDSM_PIANO_TEST_POOL", "BDSM_PIANO_POOL_REPORT"})
      unsetenv(name);
  }
  const juce::ScopedJuceInitialiser_GUI juce_init;
  return Catch::Session().run(argc, argv);
}
