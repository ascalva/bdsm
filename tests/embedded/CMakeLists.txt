# Cortex-M7 compile check: links the core into bare-metal ELFs and reports their sizes.
function(pm_add_firmware name source)
  add_executable(${name} ${source})
  target_link_libraries(${name} PRIVATE pm::core pm_warnings pm_core_rules)
  set_target_properties(${name} PROPERTIES SUFFIX ".elf")
  if(CMAKE_SIZE)
    add_custom_command(TARGET ${name} POST_BUILD
      COMMAND ${CMAKE_SIZE} --format=berkeley $<TARGET_FILE:${name}>
      COMMENT "Cortex-M7 size report")
  endif()
endfunction()

# One 40-mode string with hammer: DESIGN.md's embedded target.
pm_add_firmware(pm_firmware_smoke firmware_smoke.cpp)
# The MIDI control layer (M3 I2) on a static instance.
pm_add_firmware(pm_firmware_control firmware_control.cpp)
