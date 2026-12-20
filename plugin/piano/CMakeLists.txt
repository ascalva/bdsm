# PM Piano: VST3, AU (macOS) and Standalone. Identity placeholders: plugin/identity.cmake.
pm_add_plugin(PmPiano
  PRODUCT_NAME "${PM_PIANO_PRODUCT_NAME}"
  PLUGIN_CODE "${PM_PIANO_PLUGIN_CODE}"
  BUNDLE_ID "${PM_PIANO_BUNDLE_ID}"
  DESCRIPTION "Physical-modeling piano"
  KIND instrument
  SOURCES piano_plugin.cpp)
