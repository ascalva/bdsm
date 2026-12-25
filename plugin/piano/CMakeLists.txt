# BDSM Piano: VST3, AU (macOS) and Standalone. Identity placeholders: plugin/identity.cmake.
bdsm_add_plugin(BdsmPiano
  PRODUCT_NAME "${BDSM_PIANO_PRODUCT_NAME}"
  PLUGIN_CODE "${BDSM_PIANO_PLUGIN_CODE}"
  BUNDLE_ID "${BDSM_PIANO_BUNDLE_ID}"
  DESCRIPTION "Physical-modeling piano"
  KIND instrument
  SOURCES piano_plugin.cpp)
