# SPDX-License-Identifier: Apache-2.0
#
# A protected method's private array of records read and written a field at a
# time in place (H5-E, elide_container_round_trips: mem_read and mem_write
# sub 2), on tests/fixtures/compliance/bf_protected_record_array_in_place.vhd
# in one workspace:
#  1. generated code from the first activation (FSIM_STATIC_KERNEL_LAZY_RUNS=0)
#     passes, and the kernel placed parts in place (FSIM_PROFILE_KERNEL's
#     in_place_parts);
#  2. from the bodies the first run recorded, the bytecode tier deoptimizes
#     at the 7th elided write-back run (FSIM_STATIC_KERNEL_TEST_DEOPT=7): the
#     reference evaluator continues the method on its private array
#     register, which the hand-over refreshed from the element, and the run
#     passes;
#  3. the same again.

include("${CMAKE_CURRENT_LIST_DIR}/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE OR NOT EXISTS "${FSIM_FIXTURE}")
  message(FATAL_ERROR "FSIM_FIXTURE must name the VHDL fixture")
endif()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace "${CMAKE_CURRENT_BINARY_DIR}/fsim-in-place-parts-${workspace_id}")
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

function(expect_pass step)
  if(NOT step_output MATCHES "(^|\n|: )PASS(\r?\n|$)"
      OR step_output MATCHES "(error|fatal|failure)\\[")
    message(FATAL_ERROR "the ${step} did not pass:\n${step_output}\nworkspace: ${workspace}")
  endif()
endfunction()

run_step(compile compile -q --standard 2008 "${fixture_file}")
run_step(elaborate elaborate -q work.bf_protected_record_array_in_place)

set(ENV{FSIM_STATIC_KERNEL_LAZY_RUNS} 0)
set(ENV{FSIM_PROFILE_KERNEL} 1)
run_step("native run" simulate --engine v4)
expect_pass("native run")
if(NOT step_output MATCHES "in_place_parts=[1-9]")
  message(FATAL_ERROR "the kernel placed no element parts in place:\n${step_output}\nworkspace: ${workspace}")
endif()
unset(ENV{FSIM_PROFILE_KERNEL})

set(ENV{FSIM_STATIC_KERNEL_TEST_DEOPT} 7)
set(ENV{FSIM_STATIC_KERNEL_LAZY_RUNS} 1000000)
foreach(run IN ITEMS "forced deopt run" "cached forced deopt run")
  run_step("${run}" simulate --engine v4)
  expect_pass("${run}")
endforeach()
file(REMOVE_RECURSE "${workspace}")
