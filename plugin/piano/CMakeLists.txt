# BDSM Piano: VST3, AU (macOS) and Standalone. Identity placeholders: plugin/identity.cmake.
bdsm_add_plugin(BdsmPiano
  PRODUCT_NAME "${BDSM_PIANO_PRODUCT_NAME}"
  PLUGIN_CODE "${BDSM_PIANO_PLUGIN_CODE}"
  BUNDLE_ID "${BDSM_PIANO_BUNDLE_ID}"
  DESCRIPTION "Physical-modeling piano"
  KIND instrument
  SOURCES piano_plugin.cpp piano_editor.cpp drawing_grand_211.cpp key_row.cpp key_tables.cpp look.cpp mic_files.cpp
          mic_place.cpp mic_setup.cpp mic_strip.cpp mic_view.cpp output_table.cpp partial_bars.cpp partial_map.cpp
          pattern.cpp pen.cpp piano_drawing.cpp piano_lines.cpp pitch_chart.cpp sheet.cpp tuning_setup.cpp
          tuning_strip.cpp)
# The instrument in it (BDSM_PIANO_ENGINE, the top-level CMakeLists.txt). Public: piano_plugin.hpp names its type, and
# the tests, which read that header too, must see the same one.
if(BDSM_PIANO_ENGINE STREQUAL "grand")
  target_compile_definitions(BdsmPiano PUBLIC BDSM_PIANO_GRAND=1)
endif()

# The live soundboard's table (ADR-0012), 3 MB, computed by tools/bdsmtools and not in the repository. Given one, the
# plug-in has it built in, and its `soundboard` parameter works on any machine; without one it asks the environment's
# BDSM_PIANO_LIVE_BOARD for a file (piano_plugin.hpp).
set(BDSM_LIVE_BOARD_FILE "" CACHE FILEPATH "A live soundboard's table (*.bdsmt) to build into BDSM Piano; empty: none")
if(BDSM_PIANO_ENGINE STREQUAL "grand" AND BDSM_LIVE_BOARD_FILE)
  # Under a name of its own, from which JUCE makes the name in the code.
  configure_file("${BDSM_LIVE_BOARD_FILE}" "${CMAKE_CURRENT_BINARY_DIR}/live_board.bdsmt" COPYONLY)
  juce_add_binary_data(BdsmPianoData HEADER_NAME "bdsm_piano_data.h" NAMESPACE "bdsm_piano_data"
                       SOURCES "${CMAKE_CURRENT_BINARY_DIR}/live_board.bdsmt")
  set_target_properties(BdsmPianoData PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_link_libraries(BdsmPiano PRIVATE BdsmPianoData)
  target_compile_definitions(BdsmPiano PRIVATE BDSM_PIANO_HAS_LIVE_BOARD=1)
endif()

# The movable microphones' two files for that table, 890 MB, are too large to build in. For a build that stays on this
# machine their folder may be named here, so that a double click plays it; else the plug-in asks the environment's
# BDSM_PIANO_MIC_FILES and the user's folder (mic_files.hpp).
set(BDSM_MIC_FILES_DIR "" CACHE PATH "The folder with the microphones' files of BDSM_LIVE_BOARD_FILE; empty: none")
if(BDSM_PIANO_ENGINE STREQUAL "grand" AND BDSM_MIC_FILES_DIR)
  target_compile_definitions(BdsmPiano PRIVATE BDSM_PIANO_MIC_DIR="${BDSM_MIC_FILES_DIR}")
endif()
