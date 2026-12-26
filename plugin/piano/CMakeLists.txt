# BDSM Piano: VST3, AU (macOS) and Standalone. Identity placeholders: plugin/identity.cmake.
bdsm_add_plugin(BdsmPiano
  PRODUCT_NAME "${BDSM_PIANO_PRODUCT_NAME}"
  PLUGIN_CODE "${BDSM_PIANO_PLUGIN_CODE}"
  BUNDLE_ID "${BDSM_PIANO_BUNDLE_ID}"
  DESCRIPTION "Physical-modeling piano"
  KIND instrument
  SOURCES piano_plugin.cpp)
# The instrument in it (BDSM_PIANO_ENGINE, the top-level CMakeLists.txt). Public: piano_plugin.hpp names its type, and
# the tests, which read that header too, must see the same one.
if(BDSM_PIANO_ENGINE STREQUAL "grand")
  target_compile_definitions(BdsmPiano PUBLIC BDSM_PIANO_GRAND=1)
endif()
