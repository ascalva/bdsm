# Cortex-M7 compile check: links the core into bare-metal ELFs and reports their sizes. After each link,
# check_symbols.cmake reads its symbols with the toolchain's nm: no pthread, std::thread, atomic-wait or
# 64-bit atomic library symbol may be there (the job protocol instantiates SerialSync only on the M7).
function(bdsm_add_firmware name source)
  add_executable(${name} ${source})
  target_link_libraries(${name} PRIVATE bdsm::core bdsm_warnings bdsm_core_rules)
  set_target_properties(${name} PROPERTIES SUFFIX ".elf")
  if(CMAKE_SIZE)
    add_custom_command(TARGET ${name} POST_BUILD
      COMMAND ${CMAKE_SIZE} --format=berkeley $<TARGET_FILE:${name}>
      COMMENT "Cortex-M7 size report")
  endif()
  if(CMAKE_NM)
    add_custom_command(TARGET ${name} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DFILE=$<TARGET_FILE:${name}>
              -P ${CMAKE_CURRENT_SOURCE_DIR}/check_symbols.cmake
      COMMENT "Cortex-M7 symbol check (nm)" VERBATIM)
  else()
    message(WARNING "no nm found: ${name}'s symbol check is not run")
  endif()
endfunction()

# One 40-mode string with hammer: DESIGN.md's embedded target.
bdsm_add_firmware(bdsm_firmware_smoke firmware_smoke.cpp)
# The MIDI control layer (M3 I2) on a static instance.
bdsm_add_firmware(bdsm_firmware_control firmware_control.cpp)
# The job protocol (the P3 plan, P3.2): a synthetic job through SerialExecutor with SerialSync.
bdsm_add_firmware(bdsm_firmware_job firmware_job.cpp)
# Several clusters in one job (the P3 plan, P3.5): three keys in one MultiClusterJob.
bdsm_add_firmware(bdsm_firmware_multi firmware_multi.cpp)
