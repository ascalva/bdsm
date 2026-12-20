# The JUCE plugins (DESIGN.md "Plugin shell and hosts"), built only with PM_BUILD_PLUGINS.
# The core never includes JUCE; these targets only translate between a host and the core's
# engine facade (pm/engine/engine.hpp).
include(PmDependencies)
pm_fetch_juce()
include("${CMAKE_CURRENT_SOURCE_DIR}/identity.cmake")
include(PmPlugin)

add_subdirectory(piano)
