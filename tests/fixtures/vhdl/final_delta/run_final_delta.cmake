# SPDX-License-Identifier: Apache-2.0
#
# The time and delta the end of a run reports, for a run that FINISH stops
# and one that ends with its last event: the kernel, which runs this design's
# time steps ahead of the scheduler, reports those of the interpreter.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
foreach(variable IN ITEMS FSIM_STATIC_KERNEL FSIM_KERNEL_VERIFY FSIM_PROFILE_KERNEL)
  unset(ENV{${variable}})
endforeach()
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-final-delta-${workspace_id}")
fsim_test_workspace("${dir}")

function(step OUTPUT)
  execute_process(COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${dir}" RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "${ARGN} failed (${result})\n${stdout}\n${stderr}\nworkspace: ${dir}")
  endif()
  set(${OUTPUT} "${stdout}\n${stderr}" PARENT_SCOPE)
endfunction()

step(unused compile -q --standard 2008 "${CMAKE_CURRENT_LIST_DIR}/final_delta.vhd")
foreach(stops IN ITEMS true false)
  step(unused elaborate -q work.final_delta --generic stops=${stops})
  foreach(engine IN ITEMS interpreter v4)
    set(ENV{FSIM_PROFILE_KERNEL} 1)
    step(output simulate --engine ${engine})
    unset(ENV{FSIM_PROFILE_KERNEL})
    if(NOT output MATCHES "simulation (stopped|completed) at tick [0-9]+, delta [0-9]+")
      message(FATAL_ERROR "stops=${stops} ${engine}: no end of run reported\n${output}")
    endif()
    set(${engine}_end "${CMAKE_MATCH_0}")
  endforeach()
  if(NOT output MATCHES "delta_warps=[1-9]")
    message(FATAL_ERROR "stops=${stops}: the kernel ran no delta cycle of its own\n${output}")
  endif()
  if(NOT v4_end STREQUAL interpreter_end)
    message(FATAL_ERROR "stops=${stops}: '${v4_end}', not '${interpreter_end}'")
  endif()
  if(stops AND interpreter_end MATCHES "delta 0$")
    message(FATAL_ERROR "the stop is in delta 0: '${interpreter_end}' proves nothing")
  endif()
endforeach()
fsim_test_workspace_cleanup()
