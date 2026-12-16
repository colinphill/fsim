# SPDX-License-Identifier: Apache-2.0
#
# The elided loads' hand-over refresh on a run that restores the kernel's
# compiled bodies (elide_container_round_trips, CompiledBody::elided_loads):
# tests/fixtures/compliance/bf_protected_array_kept.vhd runs twice in one
# workspace with FSIM_STATIC_KERNEL_TEST_DEOPT=12 (the bytecode tier
# deoptimizes at the 12th elided write-back run); the second run takes the
# bodies the first recorded, and must pass as the first does.

include("${CMAKE_CURRENT_LIST_DIR}/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE OR NOT EXISTS "${FSIM_FIXTURE}")
  message(FATAL_ERROR "FSIM_FIXTURE must name the VHDL fixture")
endif()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace "${CMAKE_CURRENT_BINARY_DIR}/fsim-forced-deopt-cached-${workspace_id}")
fsim_test_workspace("${workspace}")
get_filename_component(fixture_file "${FSIM_FIXTURE}" NAME)
file(COPY_FILE "${FSIM_FIXTURE}" "${workspace}/${fixture_file}")

function(run_step step)
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${workspace}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "${step} failed (${result}):\n${output}\nworkspace: ${workspace}")
  endif()
  set(step_output "${output}" PARENT_SCOPE)
endfunction()

run_step(compile compile -q --standard 2008 "${fixture_file}")
run_step(elaborate elaborate -q work.bf_protected_array_kept)
set(ENV{FSIM_STATIC_KERNEL_TEST_DEOPT} 12)
set(ENV{FSIM_STATIC_KERNEL_LAZY_RUNS} 1000000)
foreach(run IN ITEMS first second)
  run_step("${run} run" simulate --engine v4)
  if(NOT step_output MATCHES "(^|\n|: )PASS(\r?\n|$)"
      OR step_output MATCHES "(error|fatal|failure)\\[")
    message(FATAL_ERROR "the ${run} run did not pass:\n${step_output}\nworkspace: ${workspace}")
  endif()
endforeach()
file(REMOVE_RECURSE "${workspace}")
