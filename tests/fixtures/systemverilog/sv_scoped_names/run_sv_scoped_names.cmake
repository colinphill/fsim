# SPDX-License-Identifier: Apache-2.0
#
# Names written with `::` (IEEE 1800-2023 8.23, 26.3) by their identifiers
# (gate BE R5; oracle Vivado xsim 2025.2.1):
#  - scoped_names.sv: escaped identifiers holding `::` (5.6.1) as package,
#    class, typedef, member and nested-class names beside the scoped names
#    they resemble, a parameterized class's typedef, $unit, std and a type
#    parameter's typedef;
#  - inherited_typedef.sv: a typedef inherited through a base named by a
#    type parameter, unqualified in the class and through its class scope
#    (8.13, 8.25; F-BE-06).
# The interpreter, the compiled kernel and the compiled kernel with
# FSIM_KERNEL_VERIFY must each print the case's .expected lines.

include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE_DIR OR NOT IS_DIRECTORY "${FSIM_FIXTURE_DIR}")
  message(FATAL_ERROR "FSIM_FIXTURE_DIR must name the scoped names fixture directory")
endif()
foreach(variable IN ITEMS FSIM_STATIC_KERNEL FSIM_KERNEL_VERIFY
    FSIM_PROFILE_PHASES FSIM_PROFILE_KERNEL FSIM_VERIFY_ARTIFACT)
  unset(ENV{${variable}})
endforeach()

function(run_step CASE STEP)
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${case_dir}"
    RESULT_VARIABLE result OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR
      "${CASE} ${STEP} failed (${result})\n"
      "stdout:\n${stdout}\nstderr:\n${stderr}\nworkspace: ${case_dir}")
  endif()
  string(REGEX MATCHALL "sn [^\n]*" reports "${stdout}\n${stderr}")
  list(JOIN reports "\n" reports)
  set(${STEP}_reports "${reports}" PARENT_SCOPE)
endfunction()

function(run_case CASE)
  file(READ "${FSIM_FIXTURE_DIR}/${CASE}.expected" expected)
  string(STRIP "${expected}" expected)
  string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
  set(case_dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-sv-scoped-names-${CASE}-${workspace_id}")
  fsim_test_workspace("${case_dir}")
  configure_file("${FSIM_FIXTURE_DIR}/${CASE}.sv" "${case_dir}/${CASE}.sv" COPYONLY)
  run_step(${CASE} compile compile -q --standard 2023 ${CASE}.sv)
  run_step(${CASE} elaborate elaborate -q work.top --no-aot)
  run_step(${CASE} interpreter simulate --engine interpreter)
  run_step(${CASE} kernel simulate --engine v4)
  set(ENV{FSIM_KERNEL_VERIFY} 1)
  run_step(${CASE} verified simulate --engine v4)
  unset(ENV{FSIM_KERNEL_VERIFY})
  foreach(run IN ITEMS interpreter kernel verified)
    if(NOT "${${run}_reports}" STREQUAL "${expected}")
      message(FATAL_ERROR
        "${CASE} (${run}): the reports differ from ${CASE}.expected\n"
        "Expected:\n${expected}\n${run}:\n${${run}_reports}\n"
        "workspace: ${case_dir}")
    endif()
  endforeach()
endfunction()

run_case(scoped_names)
run_case(inherited_typedef)

# Passed: remove this run's workspaces (a failure above keeps them).
fsim_test_workspace_cleanup()
