# SPDX-License-Identifier: Apache-2.0
#
# Analyzes one invalid VHDL or SystemVerilog unit with `fsim compile` and requires analysis to
# fail with the diagnostic code named on the fixture's first line:
#
#   -- fsim-expect: <code> [std=<standard>] [after=<file>] [once]
#
# With after=<file>, prerequisites/<file> is compiled first (it must be
# accepted), so a unit analyzed after its primary unit is checked alone.
# With once, the diagnostic must be reported exactly once. With only, it is
# the one error reported: no second error follows from it.

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE OR NOT EXISTS "${FSIM_FIXTURE}")
  message(FATAL_ERROR "FSIM_FIXTURE must name an analysis-error fixture")
endif()

file(STRINGS "${FSIM_FIXTURE}" header LIMIT_COUNT 1)
if(NOT header MATCHES "fsim-expect: ([A-Z0-9-]+)")
  message(FATAL_ERROR "${FSIM_FIXTURE} has no 'fsim-expect:' header")
endif()
set(expected "${CMAKE_MATCH_1}")
set(standard_args "")
if(header MATCHES "std=([0-9]+)")
  set(standard_args --standard "${CMAKE_MATCH_1}")
endif()

get_filename_component(fixture_name "${FSIM_FIXTURE}" NAME_WE)
# A SystemVerilog fixture (.sv) is analyzed as SystemVerilog, any other as
# VHDL.
get_filename_component(fixture_extension "${FSIM_FIXTURE}" LAST_EXT)
if(fixture_extension STREQUAL ".sv")
  set(fixture_language systemverilog)
else()
  set(fixture_language vhdl)
endif()
get_filename_component(fixture_file "${FSIM_FIXTURE}" NAME)
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace
  "${CMAKE_CURRENT_BINARY_DIR}/fsim-analysis-${fixture_name}-${workspace_id}")
file(MAKE_DIRECTORY "${workspace}")
file(COPY_FILE "${FSIM_FIXTURE}" "${workspace}/${fixture_file}")

if(header MATCHES "after=([A-Za-z0-9_.]+)")
  get_filename_component(fixture_directory "${FSIM_FIXTURE}" DIRECTORY)
  set(prerequisite "${fixture_directory}/prerequisites/${CMAKE_MATCH_1}")
  file(COPY_FILE "${prerequisite}" "${workspace}/${CMAKE_MATCH_1}")
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" compile -q --lang ${fixture_language} ${standard_args}
      "${CMAKE_MATCH_1}"
    WORKING_DIRECTORY "${workspace}"
    RESULT_VARIABLE prerequisite_result
    OUTPUT_VARIABLE prerequisite_output
    ERROR_VARIABLE prerequisite_output)
  if(NOT prerequisite_result STREQUAL "0")
    message(FATAL_ERROR "${fixture_name}: prerequisite ${CMAKE_MATCH_1} "
      "failed:\n${prerequisite_output}\nworkspace: ${workspace}")
  endif()
endif()
execute_process(
  COMMAND "${FSIM_EXECUTABLE}" compile -q --lang ${fixture_language} ${standard_args}
    "${fixture_file}"
  WORKING_DIRECTORY "${workspace}"
  RESULT_VARIABLE result
  OUTPUT_VARIABLE output
  ERROR_VARIABLE output)
if(result STREQUAL "0")
  message(FATAL_ERROR
    "${fixture_name} was accepted at analysis; expected ${expected}\n"
    "workspace: ${workspace}")
endif()
if(NOT output MATCHES "error\\[${expected}\\]")
  message(FATAL_ERROR
    "${fixture_name} failed without ${expected}:\n${output}\n"
    "workspace: ${workspace}")
endif()
if(header MATCHES " once( |$)")
  string(REGEX MATCHALL "error\\[${expected}\\]" reports "${output}")
  list(LENGTH reports report_count)
  if(NOT report_count EQUAL 1)
    message(FATAL_ERROR
      "${fixture_name} reported ${expected} ${report_count} times, "
      "expected once:\n${output}\nworkspace: ${workspace}")
  endif()
endif()
if(header MATCHES " only( |$)")
  string(REGEX MATCHALL "error\\[[A-Z0-9-]+\\]" reports "${output}")
  list(LENGTH reports report_count)
  if(NOT report_count EQUAL 1)
    message(FATAL_ERROR
      "${fixture_name} reported ${report_count} errors, expected only "
      "${expected}:\n${output}\nworkspace: ${workspace}")
  endif()
endif()
file(REMOVE_RECURSE "${workspace}")
