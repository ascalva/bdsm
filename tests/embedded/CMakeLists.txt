# Cortex-M7 compile check: links the core into a bare-metal ELF and reports its size.
add_executable(pm_firmware_smoke firmware_smoke.cpp)
target_link_libraries(pm_firmware_smoke PRIVATE pm::core pm_warnings pm_core_rules)
set_target_properties(pm_firmware_smoke PROPERTIES SUFFIX ".elf")

if(CMAKE_SIZE)
  add_custom_command(TARGET pm_firmware_smoke POST_BUILD
    COMMAND ${CMAKE_SIZE} --format=berkeley $<TARGET_FILE:pm_firmware_smoke>
    COMMENT "Cortex-M7 size report")
endif()
