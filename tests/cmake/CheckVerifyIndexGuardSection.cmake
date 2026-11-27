# SPDX-License-Identifier: Apache-2.0
# The per-section guard of FSIM_VERIFY_LOOKUP_INDEXES (gate BD2 K6): the
# semantic test binary looks up one lookup section (FSIM_GUARD_SECTION) in its
# guard designs three ways. Verify mode alone must succeed (exit 0, which also
# proves the section is not empty in both designs). Verify mode with
# FSIM_VERIFY_LOOKUP_CORRUPT=<section> drops every bucket of the section, as a
# faulty section builder would, and must abort (a signal, never exit status 0
# or 1) with the verify-mode message. The corruption without verify mode must
# go unnoticed. FSIM_SEMANTIC_TESTS and FSIM_GUARD_SECTION are required.
# (Fold into CheckVerifyIndexGuard.cmake as an FSIM_TEST_BINARY case when the
# linker/design-IR guard worker merges.)

cmake_minimum_required(VERSION 3.28)

foreach(FSIM_REQUIRED IN ITEMS FSIM_SEMANTIC_TESTS FSIM_GUARD_SECTION)
  if(NOT DEFINED ${FSIM_REQUIRED} OR "${${FSIM_REQUIRED}}" STREQUAL "")
    message(FATAL_ERROR "${FSIM_REQUIRED} is required")
  endif()
endforeach()
if(NOT EXISTS "${FSIM_SEMANTIC_TESTS}")
  message(FATAL_ERROR "${FSIM_SEMANTIC_TESTS} does not exist")
endif()

function(fsim_run_guard)
  execute_process(
    COMMAND "${FSIM_SEMANTIC_TESTS}" --verify-lookup-section-guard
      "${FSIM_GUARD_SECTION}"
    RESULT_VARIABLE FSIM_RESULT
    OUTPUT_VARIABLE FSIM_OUTPUT
    ERROR_VARIABLE FSIM_ERROR)
  set(FSIM_RUN_RESULT "${FSIM_RESULT}" PARENT_SCOPE)
  set(FSIM_RUN_ERROR "${FSIM_OUTPUT}${FSIM_ERROR}" PARENT_SCOPE)
endfunction()

set(ENV{FSIM_VERIFY_LOOKUP_INDEXES} 1)
unset(ENV{FSIM_VERIFY_LOOKUP_CORRUPT})
fsim_run_guard()
if(NOT "${FSIM_RUN_RESULT}" STREQUAL "0")
  message(FATAL_ERROR
    "verify mode alone failed (${FSIM_RUN_RESULT}):\n${FSIM_RUN_ERROR}")
endif()

set(ENV{FSIM_VERIFY_LOOKUP_CORRUPT} "${FSIM_GUARD_SECTION}")
fsim_run_guard()
if("${FSIM_RUN_RESULT}" STREQUAL "0" OR "${FSIM_RUN_RESULT}" STREQUAL "1")
  message(FATAL_ERROR
    "verify mode did not abort on the corrupted ${FSIM_GUARD_SECTION} "
    "section (result ${FSIM_RUN_RESULT}):\n${FSIM_RUN_ERROR}")
endif()
if(NOT FSIM_RUN_ERROR MATCHES "FSIM_VERIFY_LOOKUP_INDEXES: ")
  message(FATAL_ERROR
    "the aborted run did not print the verify-mode message "
    "(result ${FSIM_RUN_RESULT}):\n${FSIM_RUN_ERROR}")
endif()

unset(ENV{FSIM_VERIFY_LOOKUP_INDEXES})
fsim_run_guard()
if(NOT "${FSIM_RUN_RESULT}" STREQUAL "0")
  message(FATAL_ERROR
    "the corruption without verify mode failed (${FSIM_RUN_RESULT}):\n"
    "${FSIM_RUN_ERROR}")
endif()
