# BDSM Piano: VST3, AU (macOS) and Standalone. Identity placeholders: plugin/identity.cmake.
bdsm_add_plugin(BdsmPiano
  PRODUCT_NAME "${BDSM_PIANO_PRODUCT_NAME}"
  PLUGIN_CODE "${BDSM_PIANO_PLUGIN_CODE}"
  BUNDLE_ID "${BDSM_PIANO_BUNDLE_ID}"
  DESCRIPTION "Physical-modeling piano"
  KIND instrument
  SOURCES piano_plugin.cpp piano_editor.cpp board_files.cpp canvas.cpp column.cpp drawing_grand_211.cpp
          drawing_grand_274.cpp figures.cpp grand_shape.cpp key_band.cpp key_tables.cpp look.cpp mic_column.cpp
          mic_files.cpp mic_place.cpp mic_setup.cpp partial_stems.cpp pattern.cpp piano_drawing.cpp piano_figure.cpp
          plate.cpp rows.cpp signs.cpp stage.cpp string_motion.cpp tuning_column.cpp tuning_setup.cpp)
# The instrument in it (BDSM_PIANO_ENGINE, the top-level CMakeLists.txt). Public: piano_plugin.hpp names its type, and
# the tests, which read that header too, must see the same one.
if(BDSM_PIANO_ENGINE STREQUAL "grand")
  target_compile_definitions(BdsmPiano PUBLIC BDSM_PIANO_GRAND=1)
endif()

# The live soundboard's table (ADR-0012), 2 to 4 MB, computed by tools/bdsmtools and not in the repository. Given one, the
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
# The full soundboard's tables (ADR-0021), 16 to 21 MB for each sample rate, and the movable microphones' two files, a gigabyte,
# are not built in. The plug-in looks for them in its own bundle first and then in the user's folder (board_files.hpp).
