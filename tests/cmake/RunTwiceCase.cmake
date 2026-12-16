# SPDX-License-Identifier: Apache-2.0
#
# A design simulated FSIM_RUNS times (default 2) in one workspace: the first
# run builds the static kernel and records its image, bodies and generated
# code; every later run starts from what the earlier ones kept (the kernel
# image restore and the object cache). Each run must report every
# FSIM_EXPECTED text (default ": PASS") and no error, as the first does
# (audit 12-16: a restored contextual program read its signal parameter's
# 'EVENT from the wrong history, and every later run hung).

include("${CMAKE_CURRENT_LIST_DIR}/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE OR NOT EXISTS "${FSIM_FIXTURE}")
  message(FATAL_ERROR "FSIM_FIXTURE must name the VHDL fixture")
endif()
if(NOT DEFINED FSIM_TOP)
  message(FATAL_ERROR "FSIM_TOP must name the design's top")
endif()
if(NOT DEFINED FSIM_RUNS)
  set(FSIM_RUNS 2)
endif()
if(NOT DEFINED FSIM_EXPECTED)
  set(FSIM_EXPECTED ": PASS")
endif()
# FSIM_LAZY_RUNS: the static kernel's lazy threshold for every run (0:
# generated code from the first activation).
if(DEFINED FSIM_LAZY_RUNS)
  set(ENV{FSIM_STATIC_KERNEL_LAZY_RUNS} "${FSIM_LAZY_RUNS}")
endif()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace "${CMAKE_CURRENT_BINARY_DIR}/fsim-run-twice-${workspace_id}")
fsim_test_workspace("${workspace}")
get_filename_component(fixture_file "${FSIM_FIXTURE}" NAME)
file(COPY_FILE "${FSIM_FIXTURE}" "${workspace}/${fixture_file}")

function(run_step step timeout)
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${workspace}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
    TIMEOUT ${timeout})
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "${step} failed (${result}):\n${output}\nworkspace: ${workspace}")
  endif()
  set(step_output "${output}" PARENT_SCOPE)
endfunction()

run_step(compile 120 compile -q --standard 2008 "${fixture_file}")
run_step(elaborate 120 elaborate -q "work.${FSIM_TOP}")
foreach(index RANGE 1 ${FSIM_RUNS})
  # (A run that never ends is the failure this case exists for.)
  run_step("run ${index}" 60 simulate)
  foreach(expected IN LISTS FSIM_EXPECTED)
    string(FIND "${step_output}" "${expected}" found)
    if(found EQUAL -1)
      message(FATAL_ERROR "run ${index}: missing '${expected}':\n${step_output}\nworkspace: ${workspace}")
    endif()
  endforeach()
  if(step_output MATCHES "(error|fatal|failure)\\[")
    message(FATAL_ERROR "run ${index} reported an error:\n${step_output}\nworkspace: ${workspace}")
  endif()
endforeach()
file(REMOVE_RECURSE "${workspace}")
