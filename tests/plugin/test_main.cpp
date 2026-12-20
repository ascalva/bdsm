// Catch2's session inside a JUCE initialiser: host parameters, state and the editor need
// JUCE's message manager.
#include <catch2/catch_session.hpp>
#include <juce_events/juce_events.h>

int main(int argc, char* argv[]) {
  const juce::ScopedJuceInitialiser_GUI juce_init;
  return Catch::Session().run(argc, argv);
}
