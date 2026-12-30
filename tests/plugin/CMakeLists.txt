# Plugin-layer tests (BDSM_BUILD_PLUGINS with BDSM_BUILD_TESTS): BDSM Piano's processor through
# JUCE's AudioProcessor API, with no host. Label "plugin": ctest --preset plugins runs them.
include(BdsmDependencies)
bdsm_fetch_catch2()
include(Catch)

# test_plugin.cpp: parameters, buses, MIDI, state. test_plugin_pool.cpp: the instance's threads (ADR-0003
# 5.4-5.6; the P6 plan, P6.5). test_plugin_realtime.cpp: what a block may do on each of them, by the
# per-thread probe (tests/cpp/rt_probe.cpp), whose object holds the binary's only operator new.
# test_plugin_grand.cpp: the processor over the whole piano, whichever engine this build put into the plug-in
# (BDSM_PIANO_ENGINE); the three others run over that one. test_plugin_boards.cpp: its full soundboard, and what
# plays where that cannot be had. test_plugin_metal.cpp: the metal in the bass on it. test_plugin_second.cpp:
# the second piano. test_plugin_mics.cpp: the movable microphones. test_plugin_tuning.cpp: its tunings.
# test_plugin_window.cpp: its window, and the hands in it. test_plugin_figures.cpp: the window's figures.
# test_plugin_strings.cpp: the strings' partials in it. test_plugin_pictures.cpp: hidden, the window as images
# ("test_plugin [.window-image]").
# test_plugin_live.cpp: hidden, a performance in time and what its blocks take ("test_plugin [.live]").
add_executable(test_plugin test_main.cpp test_plugin.cpp test_plugin_boards.cpp test_plugin_grand.cpp
               test_plugin_live.cpp test_plugin_mics.cpp test_plugin_pool.cpp test_plugin_realtime.cpp
               test_plugin_metal.cpp test_plugin_second.cpp test_plugin_strings.cpp test_plugin_tuning.cpp
               test_plugin_window.cpp test_plugin_figures.cpp test_plugin_pictures.cpp)
# BdsmPiano is JUCE's shared-code library: the processor, the engine and the JUCE modules,
# compiled once. It links the modules privately, so the tests add their include root.
target_include_directories(test_plugin SYSTEM PRIVATE "${JUCE_MODULES_DIR}")
target_include_directories(test_plugin PRIVATE
  "${PROJECT_SOURCE_DIR}/plugin/piano"
  "${PROJECT_SOURCE_DIR}/bench"       # the reader of MIDI files (bdsm_threads/midi_file.hpp)
  "${PROJECT_SOURCE_DIR}/tests/cpp")  # the pools' fixtures, the host's stand-ins and the probe
target_link_libraries(test_plugin PRIVATE BdsmPiano bdsm_rt_probe bdsm_warnings Catch2::Catch2)
if(APPLE)
  # The file's one function must be compiled as JUCE's modules are (the file says why).
  target_sources(test_plugin PRIVATE juce_workgroup_mac.cpp)
  set_source_files_properties(juce_workgroup_mac.cpp PROPERTIES COMPILE_OPTIONS "-xobjective-c++")
endif()
# The cases with threads ("[pool]") one at a time: their workers spin, so they want the cores to themselves.
catch_discover_tests(test_plugin DISCOVERY_MODE PRE_TEST TEST_SPEC "~[pool]"
                     PROPERTIES LABELS "plugin" TIMEOUT 300)
catch_discover_tests(test_plugin DISCOVERY_MODE PRE_TEST TEST_SPEC "[pool]"
                     PROPERTIES LABELS "plugin" RUN_SERIAL TRUE TIMEOUT 900)

# A validator's run in small: the environment asks BDSM Piano for a pool and a report, a hidden case plays three
# spans, and the checker of such runs (scripts/check_pool_report.py) reads what it wrote; its few blocks are full
# of work, so the worker's joins are asked for all the same (--joins-from 1).
find_package(Python3 3.9 COMPONENTS Interpreter REQUIRED)
add_test(NAME plugin_pool_report
  COMMAND sh -c "rm -rf \"$1\" && mkdir -p \"$1\" && BDSM_PIANO_TEST_POOL=offline:2 BDSM_PIANO_POOL_REPORT=\"$1\" \"$2\" \"[.pool-report]\" && \"$3\" \"$4\" \"$1\" --expect any=offline:2 --joins-from 1"
          sh "${CMAKE_CURRENT_BINARY_DIR}/pool-report" "$<TARGET_FILE:test_plugin>"
          "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/scripts/check_pool_report.py")
set_tests_properties(plugin_pool_report PROPERTIES LABELS "plugin" RUN_SERIAL TRUE TIMEOUT 300)

# The built VST3 as a host sees it (vst3_bus_info.cpp): its sidechain must be a kAux bus.
# macOS only (the inspector enters the bundle through bundleEntry); sanitized builds build
# no plugin binaries.
if(APPLE AND NOT BDSM_SANITIZE AND TARGET BdsmPiano_VST3)
  add_executable(vst3_bus_info vst3_bus_info.cpp)
  target_include_directories(vst3_bus_info SYSTEM PRIVATE
    "${JUCE_MODULES_DIR}/juce_audio_processors_headless/format_types/VST3_SDK")
  target_link_libraries(vst3_bus_info PRIVATE bdsm_warnings "-framework CoreFoundation")
  add_dependencies(vst3_bus_info BdsmPiano_VST3)
  add_test(NAME vst3_sidechain_bus
    COMMAND vst3_bus_info "$<TARGET_BUNDLE_DIR:BdsmPiano_VST3>" "$<TARGET_FILE:BdsmPiano_VST3>")
  set_tests_properties(vst3_sidechain_bus PROPERTIES LABELS "plugin")
endif()

# In a RealtimeSanitizer build: the canary must be reported, or the checks are not live.
if("realtime" IN_LIST BDSM_SANITIZE)
  add_test(NAME rtsan_canary COMMAND test_plugin "[.rtsan-canary]")
  set_tests_properties(rtsan_canary PROPERTIES
    LABELS "plugin"
    ENVIRONMENT "RTSAN_OPTIONS=abort_on_error=0"
    PASS_REGULAR_EXPRESSION "RealtimeSanitizer")
endif()

# All that this label and the validators need, and none of the core's own tests, which take six times as long to
# compile and which the other presets build and run: cmake --build --preset plugins --target plugin_layer. A sanitized
# build has no plugin binaries (cmake/BdsmPlugin.cmake).
add_custom_target(plugin_layer)
add_dependencies(plugin_layer test_plugin)
if(NOT BDSM_SANITIZE)
  add_dependencies(plugin_layer BdsmPiano_All)
endif()
if(TARGET vst3_bus_info)
  add_dependencies(plugin_layer vst3_bus_info)
endif()
