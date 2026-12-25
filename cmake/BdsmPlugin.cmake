# bdsm_add_plugin(): the CMake half of the plugin template (the C++ half is plugin/common).
# Every BDSM plugin target (BDSM Piano now; BDSM Kit, BDSM Winds and BDSM Resonator FX later) is made
# with it, so all share the formats, the JUCE configuration, the identity in
# plugin/identity.cmake and the processor base class.
#
#   bdsm_add_plugin(<target>
#     PRODUCT_NAME <name>          plugin and file name
#     PLUGIN_CODE <4 chars>        AU subtype; with the manufacturer code, the VST3 class IDs
#     BUNDLE_ID <reverse DNS>
#     DESCRIPTION <text>
#     KIND instrument|effect       instrument: a synth (AU aumu); both take MIDI
#     SOURCES <file>...)
#
# Makes <target>, JUCE's shared-code static library (plugin code plus the JUCE modules; the
# tests link it), and <target>_VST3, <target>_AU (macOS), <target>_Standalone and
# <target>_All. The bundles stay in the build tree: nothing is ever copied into a system
# plugin folder. Include after bdsm_fetch_juce() and plugin/identity.cmake.

set(BDSM_PLUGIN_COMMON_DIR "${PROJECT_SOURCE_DIR}/plugin/common")
set(BDSM_PLUGIN_COMMON_SOURCES
  "${BDSM_PLUGIN_COMMON_DIR}/engine_processor.cpp"
  "${BDSM_PLUGIN_COMMON_DIR}/state.cpp")

function(bdsm_add_plugin target)
  cmake_parse_arguments(PARSE_ARGV 1 arg ""
    "PRODUCT_NAME;PLUGIN_CODE;BUNDLE_ID;DESCRIPTION;KIND" "SOURCES")
  if(arg_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "bdsm_add_plugin(${target}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
  endif()
  foreach(required PRODUCT_NAME PLUGIN_CODE BUNDLE_ID KIND SOURCES)
    if(NOT arg_${required})
      message(FATAL_ERROR "bdsm_add_plugin(${target}): ${required} is required")
    endif()
  endforeach()
  if(arg_KIND STREQUAL "instrument")
    set(is_synth TRUE)
  elseif(arg_KIND STREQUAL "effect")
    set(is_synth FALSE)
  else()
    message(FATAL_ERROR "bdsm_add_plugin(${target}): KIND must be instrument or effect")
  endif()
  string(MAKE_C_IDENTIFIER "${arg_PRODUCT_NAME}" export_prefix)

  juce_add_plugin(${target}
    PRODUCT_NAME "${arg_PRODUCT_NAME}"
    PLUGIN_NAME "${arg_PRODUCT_NAME}"
    DESCRIPTION "${arg_DESCRIPTION}"
    VERSION "${PROJECT_VERSION}"
    COMPANY_NAME "${BDSM_PLUGIN_COMPANY_NAME}"
    PLUGIN_MANUFACTURER_CODE "${BDSM_PLUGIN_MANUFACTURER_CODE}"
    PLUGIN_CODE "${arg_PLUGIN_CODE}"
    BUNDLE_ID "${arg_BUNDLE_ID}"
    FORMATS VST3 AU Standalone
    IS_SYNTH ${is_synth}
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_EXPORT_PREFIX "${export_prefix}AU"
    AU_SANDBOX_SAFE TRUE
    # The Standalone opens audio input only for the sidechain; macOS asks for this text.
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "${arg_PRODUCT_NAME} reads audio input only for its sidechain."
    COPY_PLUGIN_AFTER_BUILD FALSE)

  target_sources(${target} PRIVATE ${arg_SOURCES} ${BDSM_PLUGIN_COMMON_SOURCES})
  target_include_directories(${target} PUBLIC "${BDSM_PLUGIN_COMMON_DIR}")
  target_compile_definitions(${target} PUBLIC
    JUCE_WEB_BROWSER=0             # no WebKit (Linux: no webkit2gtk) and no WebView2
    JUCE_USE_CURL=0                # no libcurl: the plugins never use the network
    JUCE_VST3_CAN_REPLACE_VST2=0   # there never was a VST2 build
    JUCE_STRICT_REFCOUNTEDPOINTER=1)
  # Not juce_recommended_warning_flags: they would also reach the core's headers (-Wfloat-equal
  # on its deliberate exact comparisons). First-party sources get bdsm_warnings below instead.
  # The pools (pools/), whose threads run the engine's jobs: public, since the tests include worker_pool.hpp.
  # They bring the core with them, which is why it is not named here: it would stand on the link line twice.
  # On macOS their workgroups come with a framework of the system's (AudioToolbox, which JUCE links already).
  target_link_libraries(${target}
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags bdsm::pools $<TARGET_NAME_IF_EXISTS:bdsm::pools_workgroups>)

  # A sanitized build (BDSM_SANITIZE) builds the shared code and the tests, never the plugin
  # binaries: a sanitizer runtime does not belong in a module that hosts load.
  if(BDSM_SANITIZE)
    foreach(format_target ${target}_VST3 ${target}_AU ${target}_Standalone ${target}_All)
      if(TARGET ${format_target})
        set_target_properties(${format_target} PROPERTIES EXCLUDE_FROM_ALL TRUE)
      endif()
    endforeach()
  endif()

  # The project's warning set (and -Werror with BDSM_WERROR) for first-party sources only: the
  # JUCE module sources compiled into the same target keep JUCE's own flags.
  set_source_files_properties(${arg_SOURCES} ${BDSM_PLUGIN_COMMON_SOURCES}
    TARGET_DIRECTORY ${target}
    PROPERTIES COMPILE_OPTIONS "$<TARGET_PROPERTY:bdsm_warnings,INTERFACE_COMPILE_OPTIONS>")
endfunction()
