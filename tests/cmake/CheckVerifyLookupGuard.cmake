# SPDX-License-Identifier: Apache-2.0
# The FSIM_VERIFY_LOOKUP_INDEXES guards (gate BD2 E1, owner 11-21; K6): an
# unreported in-place rename (--verify-lookup-guard, the default) or a
# corrupted index bucket (--verify-lookup-index-guard, FSIM_GUARD_ARGUMENT)
# must abort the next lookup in verify mode; --verify-lookup-section-guard with
# FSIM_GUARD_SECTION drops every bucket of one named lookup section.

cmake_minimum_required(VERSION 3.28)

if(NOT DEFINED FSIM_SEMANTIC_TESTS OR NOT EXISTS "${FSIM_SEMANTIC_TESTS}")
  message(FATAL_ERROR "FSIM_SEMANTIC_TESTS must name the fsim_semantic_tests binary")
endif()
if(NOT DEFINED FSIM_GUARD_ARGUMENT)
  set(FSIM_GUARD_ARGUMENT --verify-lookup-guard)
endif()

# Set in this script's environment (inherited by the child): a `cmake -E env`
# wrapper would turn the child's abort into its own exit code 1.
if(DEFINED FSIM_GUARD_SECTION)
  list(APPEND FSIM_GUARD_ARGUMENT "${FSIM_GUARD_SECTION}")
endif()
set(ENV{FSIM_VERIFY_LOOKUP_INDEXES} 1)
execute_process(
  COMMAND "${FSIM_SEMANTIC_TESTS}" ${FSIM_GUARD_ARGUMENT}
  RESULT_VARIABLE FSIM_RESULT
  OUTPUT_VARIABLE FSIM_OUTPUT
  ERROR_VARIABLE FSIM_ERROR)

if("${FSIM_RESULT}" STREQUAL "0" OR "${FSIM_RESULT}" STREQUAL "1")
  message(FATAL_ERROR
    "verify mode did not abort (${FSIM_GUARD_ARGUMENT}, result ${FSIM_RESULT}):\n"
    "${FSIM_OUTPUT}${FSIM_ERROR}")
endif()
if(NOT FSIM_ERROR MATCHES "FSIM_VERIFY_LOOKUP_INDEXES: ")
  message(FATAL_ERROR
    "the guard process failed without the verify-mode message (result ${FSIM_RESULT}):\n"
    "${FSIM_OUTPUT}${FSIM_ERROR}")
endif()
