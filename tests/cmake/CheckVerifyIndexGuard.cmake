# SPDX-License-Identifier: Apache-2.0
# The owner guards of FSIM_VERIFY_LOOKUP_INDEXES (gate BD2 K6): an index an
# owner builds (SystemVerilog model symbols, class specializations, the VHPI
# service's HIR and design indexes) is checked against a fresh build of it.
# FSIM_VERIFY_LOOKUP_CORRUPT=<owner> empties the built index first, as a faulty
# builder would. The case compiles, elaborates and simulates one design three
# ways: verify mode alone must succeed; verify mode with the corrupted index
# must abort (a signal, never exit status 0 or 1) with the verify-mode message
# naming FSIM_SITE; the corruption without verify mode must go unnoticed.
# Two shapes. A CLI case (FSIM_EXECUTABLE, FSIM_WORK_DIR, FSIM_SOURCE,
# FSIM_TOP) compiles, elaborates and simulates one design; FSIM_STEPS limits
# the steps (default compile;elaborate;simulate), FSIM_ELABORATE_OPTIONS adds
# elaborate options, and FSIM_INTERFACE with FSIM_PLUGIN loads a VPI or VHPI
# plug-in at `fsim simulate`. A test-binary case (FSIM_TEST_BINARY, with
# FSIM_TEST_ARGUMENTS) runs one in-process test that builds the owner's index.
# FSIM_OWNER and FSIM_SITE are required in both.

cmake_minimum_required(VERSION 3.28)

foreach(FSIM_REQUIRED IN ITEMS FSIM_OWNER FSIM_SITE)
  if(NOT DEFINED ${FSIM_REQUIRED} OR "${${FSIM_REQUIRED}}" STREQUAL "")
    message(FATAL_ERROR "${FSIM_REQUIRED} is required")
  endif()
endforeach()
include("${CMAKE_CURRENT_LIST_DIR}/FsimTestWorkspace.cmake")
if(DEFINED FSIM_TEST_BINARY)
  if(NOT EXISTS "${FSIM_TEST_BINARY}")
    message(FATAL_ERROR "FSIM_TEST_BINARY must name the test binary")
  endif()
  # The test binary makes its project folder in the temporary directory; the
  # corrupted-index run aborts before its cleanup runs, so the temporary
  # directory is a recorded workspace of this case, removed at the end.
  fsim_test_case_workspace(FSIM_TEMPORARY_DIR "index-guard/${FSIM_OWNER}")
  set(ENV{TMPDIR} "${FSIM_TEMPORARY_DIR}")
  set(ENV{TMP} "${FSIM_TEMPORARY_DIR}")
  set(ENV{TEMP} "${FSIM_TEMPORARY_DIR}")
else()
  foreach(FSIM_REQUIRED IN ITEMS FSIM_EXECUTABLE FSIM_WORK_DIR FSIM_SOURCE
      FSIM_TOP)
    if(NOT DEFINED ${FSIM_REQUIRED} OR "${${FSIM_REQUIRED}}" STREQUAL "")
      message(FATAL_ERROR "${FSIM_REQUIRED} is required")
    endif()
  endforeach()

  fsim_test_case_workspace(FSIM_WORK_DIR "${FSIM_WORK_DIR}")
  get_filename_component(FSIM_SOURCE_NAME "${FSIM_SOURCE}" NAME)
  configure_file("${FSIM_SOURCE}" "${FSIM_WORK_DIR}/${FSIM_SOURCE_NAME}" COPYONLY)
endif()

set(FSIM_LIBRARY_ARGUMENTS "")
if(DEFINED FSIM_INTERFACE AND NOT "${FSIM_INTERFACE}" STREQUAL "")
  set(FSIM_LIBRARY_ARGUMENTS "--${FSIM_INTERFACE}" "${FSIM_PLUGIN}")
endif()
if(NOT DEFINED FSIM_STEPS)
  set(FSIM_STEPS compile elaborate simulate)
endif()

# Runs the case; FSIM_RUN_RESULT is the first non-zero result ("0" when all
# succeed) and FSIM_RUN_ERROR the output of that step.
function(fsim_run_steps)
  set(FSIM_RUN_RESULT 0 PARENT_SCOPE)
  set(FSIM_RUN_ERROR "" PARENT_SCOPE)
  if(DEFINED FSIM_TEST_BINARY)
    execute_process(
      COMMAND "${FSIM_TEST_BINARY}" ${FSIM_TEST_ARGUMENTS}
      RESULT_VARIABLE FSIM_RESULT
      OUTPUT_VARIABLE FSIM_OUTPUT
      ERROR_VARIABLE FSIM_ERROR)
    if(NOT "${FSIM_RESULT}" STREQUAL "0")
      set(FSIM_RUN_RESULT "${FSIM_RESULT}" PARENT_SCOPE)
      set(FSIM_RUN_ERROR "${FSIM_OUTPUT}${FSIM_ERROR}" PARENT_SCOPE)
    endif()
    return()
  endif()
  foreach(FSIM_STEP IN LISTS FSIM_STEPS)
    if(FSIM_STEP STREQUAL "compile")
      set(FSIM_ARGUMENTS compile ${FSIM_COMPILE_OPTIONS} "${FSIM_SOURCE_NAME}")
    elseif(FSIM_STEP STREQUAL "elaborate")
      set(FSIM_ARGUMENTS elaborate ${FSIM_ELABORATE_OPTIONS} "${FSIM_TOP}")
    else()
      set(FSIM_ARGUMENTS simulate ${FSIM_LIBRARY_ARGUMENTS})
    endif()
    execute_process(
      COMMAND "${FSIM_EXECUTABLE}" ${FSIM_ARGUMENTS}
      WORKING_DIRECTORY "${FSIM_WORK_DIR}"
      RESULT_VARIABLE FSIM_RESULT
      OUTPUT_VARIABLE FSIM_OUTPUT
      ERROR_VARIABLE FSIM_ERROR)
    if(NOT "${FSIM_RESULT}" STREQUAL "0")
      set(FSIM_RUN_RESULT "${FSIM_RESULT}" PARENT_SCOPE)
      set(FSIM_RUN_ERROR "${FSIM_STEP}: ${FSIM_OUTPUT}${FSIM_ERROR}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

# Verify mode alone: the design is sound, nothing aborts.
set(ENV{FSIM_VERIFY_LOOKUP_INDEXES} 1)
unset(ENV{FSIM_VERIFY_LOOKUP_CORRUPT})
fsim_run_steps()
if(NOT "${FSIM_RUN_RESULT}" STREQUAL "0")
  message(FATAL_ERROR
    "verify mode alone failed (${FSIM_RUN_RESULT}):\n${FSIM_RUN_ERROR}")
endif()

# Verify mode with the corrupted index: the check must abort.
set(ENV{FSIM_VERIFY_LOOKUP_CORRUPT} "${FSIM_OWNER}")
fsim_run_steps()
if("${FSIM_RUN_RESULT}" STREQUAL "0" OR "${FSIM_RUN_RESULT}" STREQUAL "1")
  message(FATAL_ERROR
    "verify mode did not abort on the corrupted ${FSIM_OWNER} index "
    "(result ${FSIM_RUN_RESULT}):\n${FSIM_RUN_ERROR}")
endif()
if(NOT FSIM_RUN_ERROR MATCHES "FSIM_VERIFY_LOOKUP_INDEXES: ")
  message(FATAL_ERROR
    "the aborted run did not print the verify-mode message "
    "(result ${FSIM_RUN_RESULT}):\n${FSIM_RUN_ERROR}")
endif()
string(FIND "${FSIM_RUN_ERROR}" "${FSIM_SITE}" FSIM_SITE_OFFSET)
if(FSIM_SITE_OFFSET EQUAL -1)
  message(FATAL_ERROR
    "the abort does not name \"${FSIM_SITE}\":\n${FSIM_RUN_ERROR}")
endif()
message(STATUS "aborted (${FSIM_RUN_RESULT}): ${FSIM_RUN_ERROR}")

# The corruption without verify mode goes unnoticed.
unset(ENV{FSIM_VERIFY_LOOKUP_INDEXES})
fsim_run_steps()
if(NOT "${FSIM_RUN_RESULT}" STREQUAL "0")
  message(FATAL_ERROR
    "the corruption without verify mode failed (${FSIM_RUN_RESULT}):\n"
    "${FSIM_RUN_ERROR}")
endif()
fsim_test_workspace_cleanup()
