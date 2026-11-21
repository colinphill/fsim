# SPDX-License-Identifier: Apache-2.0
# The FSIM_VERIFY_LOOKUP_INDEXES guard (gate BD2 E1, owner 11-21): an
# unreported in-place rename must abort the next lookup in verify mode.

cmake_minimum_required(VERSION 3.28)

if(NOT DEFINED FSIM_SEMANTIC_TESTS OR NOT EXISTS "${FSIM_SEMANTIC_TESTS}")
  message(FATAL_ERROR "FSIM_SEMANTIC_TESTS must name the fsim_semantic_tests binary")
endif()

# Set in this script's environment (inherited by the child): a `cmake -E env`
# wrapper would turn the child's abort into its own exit code 1.
set(ENV{FSIM_VERIFY_LOOKUP_INDEXES} 1)
execute_process(
  COMMAND "${FSIM_SEMANTIC_TESTS}" --verify-lookup-guard
  RESULT_VARIABLE FSIM_RESULT
  OUTPUT_VARIABLE FSIM_OUTPUT
  ERROR_VARIABLE FSIM_ERROR)

if("${FSIM_RESULT}" STREQUAL "0" OR "${FSIM_RESULT}" STREQUAL "1")
  message(FATAL_ERROR
    "verify mode did not abort on an unreported rename (result ${FSIM_RESULT}):\n"
    "${FSIM_OUTPUT}${FSIM_ERROR}")
endif()
if(NOT FSIM_ERROR MATCHES "FSIM_VERIFY_LOOKUP_INDEXES: ")
  message(FATAL_ERROR
    "the guard process failed without the verify-mode message (result ${FSIM_RESULT}):\n"
    "${FSIM_OUTPUT}${FSIM_ERROR}")
endif()
