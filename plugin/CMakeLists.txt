# The JUCE plugins (DESIGN.md "Plugin shell and hosts"), built only with BDSM_BUILD_PLUGINS.
# The core never includes JUCE; these targets only translate between a host and the core's
# engine facade (bdsm/engine/engine.hpp).
include(BdsmDependencies)
bdsm_fetch_juce()
include("${CMAKE_CURRENT_SOURCE_DIR}/identity.cmake")
include(BdsmPlugin)

add_subdirectory(piano)
