# SPDX-License-Identifier: Apache-2.0
#
# Code a run compiles after the kernel's templates (the warm manifest's late
# entries, closure audit item 3 a): with FSIM_STATIC_KERNEL_TEST_OPERATION_TIER
# the fixture's VHDL thread runs on its operation tier, whose code the first
# run compiles through the code generator; the second run, in the same
# workspace, must link that code without the generator
# (`static-kernel-codegen late-linked-without-generator=N`) and pass as the
# first does; a third run under another code generation level must compile
# its own code.

include("${CMAKE_CURRENT_LIST_DIR}/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE OR NOT EXISTS "${FSIM_FIXTURE}")
  message(FATAL_ERROR "FSIM_FIXTURE must name the VHDL fixture")
endif()
if(NOT DEFINED FSIM_TOP OR FSIM_TOP STREQUAL "")
  message(FATAL_ERROR "FSIM_TOP must name the top entity")
endif()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace "${CMAKE_CURRENT_BINARY_DIR}/fsim-late-template-cached-${workspace_id}")
fsim_test_workspace("${workspace}")
get_filename_component(fixture_file "${FSIM_FIXTURE}" NAME)
file(COPY_FILE "${FSIM_FIXTURE}" "${workspace}/${fixture_file}")

function(run_step step)
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${workspace}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE errors)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "${step} failed (${result}):\n${output}${errors}\nworkspace: ${workspace}")
  endif()
  set(step_output "${output}" PARENT_SCOPE)
  set(step_errors "${errors}" PARENT_SCOPE)
endfunction()

run_step(compile compile -q --standard 2008 "${fixture_file}")
run_step(elaborate elaborate -q "work.${FSIM_TOP}")
set(ENV{FSIM_STATIC_KERNEL_TEST_OPERATION_TIER} 1)
set(ENV{FSIM_KERNEL_TIER_THRESHOLD} 0)
set(ENV{FSIM_PROFILE_PHASES} 1)
foreach(run IN ITEMS first second)
  run_step("${run} run" simulate --engine v4)
  if(NOT step_output MATCHES "(^|\n|: )PASS(\r?\n|$)"
      OR step_output MATCHES "(error|fatal|failure)\\[")
    message(FATAL_ERROR "the ${run} run did not pass:\n${step_output}\nworkspace: ${workspace}")
  endif()
  set(${run}_errors "${step_errors}")
endforeach()
# The first run compiles the operation-tier code; the second links it
# without the code generator and compiles nothing.
if(NOT first_errors MATCHES "static-kernel-codegen templates=[1-9]")
  message(FATAL_ERROR "the first run compiled no operation-tier code:\n${first_errors}\nworkspace: ${workspace}")
endif()
if(NOT second_errors MATCHES "static-kernel-codegen late-linked-without-generator=[1-9]"
    OR second_errors MATCHES "static-kernel-codegen templates=")
  message(FATAL_ERROR "the second run did not link the operation-tier code without the code generator:\n${second_errors}\nworkspace: ${workspace}")
endif()
# Code compiled under other generator settings is not linked: a run with
# another code generation level compiles its own (the manifest's key names
# the settings).
set(ENV{FSIM_STATIC_KERNEL_CODEGEN_LEVEL} 2)
run_step("other settings run" simulate --engine v4)
unset(ENV{FSIM_STATIC_KERNEL_CODEGEN_LEVEL})
if(NOT step_output MATCHES "(^|\n|: )PASS(\r?\n|$)")
  message(FATAL_ERROR "the run under other settings did not pass:\n${step_output}\nworkspace: ${workspace}")
endif()
if(step_errors MATCHES "late-linked-without-generator"
    OR NOT step_errors MATCHES "static-kernel-codegen templates=[1-9]")
  message(FATAL_ERROR "the run under other settings linked code compiled under the first settings:\n${step_errors}\nworkspace: ${workspace}")
endif()
file(REMOVE_RECURSE "${workspace}")
