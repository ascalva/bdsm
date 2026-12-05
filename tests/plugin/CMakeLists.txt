# Plugin-layer tests (PM_BUILD_PLUGINS with PM_BUILD_TESTS): PM Piano's processor through
# JUCE's AudioProcessor API, with no host. Label "plugin": ctest --preset plugins runs them.
include(PmDependencies)
pm_fetch_catch2()
include(Catch)

add_executable(test_plugin test_main.cpp test_plugin.cpp test_plugin_realtime.cpp)
# PmPiano is JUCE's shared-code library: the processor, the engine and the JUCE modules,
# compiled once. It links the modules privately, so the tests add their include root.
target_include_directories(test_plugin SYSTEM PRIVATE "${JUCE_MODULES_DIR}")
target_include_directories(test_plugin PRIVATE "${PROJECT_SOURCE_DIR}/plugin/piano")
target_link_libraries(test_plugin PRIVATE PmPiano pm::core pm_warnings Catch2::Catch2)
catch_discover_tests(test_plugin DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "plugin")

# In a RealtimeSanitizer build: the canary must be reported, or the checks are not live.
if("realtime" IN_LIST PM_SANITIZE)
  add_test(NAME rtsan_canary COMMAND test_plugin "[.rtsan-canary]")
  set_tests_properties(rtsan_canary PROPERTIES
    LABELS "plugin"
    ENVIRONMENT "RTSAN_OPTIONS=abort_on_error=0"
    PASS_REGULAR_EXPRESSION "RealtimeSanitizer")
endif()
