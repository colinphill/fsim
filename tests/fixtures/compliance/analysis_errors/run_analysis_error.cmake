# SPDX-License-Identifier: Apache-2.0
#
# Analyzes invalid VHDL or SystemVerilog units with `fsim compile` and requires analysis to
# fail with the diagnostic code each case of the fixture's header names:
#
#   -- fsim-expect: <code> [std=<standard>] [after=<file>] [once] [only] [line=<n>] [lines=<first>-<last>]
#   -- fsim-expect-text: <text>      (optional, belongs to the case above)
#
# With after=<file>, prerequisites/<file> is compiled first (it must be
# accepted), so a unit analyzed after its primary unit is checked alone.
# With once, the diagnostic must be reported exactly once. With only, it is
# the one error reported: no second error follows from it. With line=<n>, the
# code is reported at line n of the file; with a text line, a report of the
# case contains the text.
#
# A file of one case is checked on the whole output. A file of several cases
# has one header line per case, each with lines=: the case's own lines of the
# file. Each error report is the case's whose lines hold its position, and
# each case is checked on its own reports as a file of one case is; an error
# report outside every case's lines fails the file. As in a file of one
# case, only error reports count for a case's code, once and only; a fatal
# report outside every case's lines fails the file too. All cases name one
# standard; after= is for a file of one case. A failing file names each
# failing case.

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE OR NOT EXISTS "${FSIM_FIXTURE}")
  message(FATAL_ERROR "FSIM_FIXTURE must name an analysis-error fixture")
endif()

# The header, read line by line as text.
file(READ "${FSIM_FIXTURE}" fixture_text)
macro(next_header_line out)
  string(FIND "${fixture_text}" "\n" newline_at)
  if(newline_at EQUAL -1)
    set(${out} "${fixture_text}")
    set(fixture_text "")
  else()
    string(SUBSTRING "${fixture_text}" 0 ${newline_at} ${out})
    math(EXPR newline_at "${newline_at} + 1")
    string(SUBSTRING "${fixture_text}" ${newline_at} -1 fixture_text)
  endif()
endmacro()
set(case_count 0)
set(standard_args "")
foreach(header_pass RANGE 1 1000)
  next_header_line(line)
  if(case_count GREATER 0 AND case_text_${case_count} STREQUAL ""
      AND line MATCHES "fsim-expect-text: (.+)$")
    set(case_text_${case_count} "${CMAKE_MATCH_1}")
    continue()
  endif()
  if(NOT line MATCHES "fsim-expect: ([A-Z0-9-]+)")
    break()
  endif()
  math(EXPR case_count "${case_count} + 1")
  set(case_code_${case_count} "${CMAKE_MATCH_1}")
  set(case_line_${case_count} "${line}")
  set(case_text_${case_count} "")
  set(case_standard "")
  if(line MATCHES "std=([0-9]+)")
    set(case_standard --standard "${CMAKE_MATCH_1}")
  endif()
  if(case_count GREATER 1 AND NOT "${case_standard}" STREQUAL "${standard_args}")
    message(FATAL_ERROR "${FSIM_FIXTURE}: all cases must name one standard")
  endif()
  set(standard_args ${case_standard})
endforeach()
if(case_count EQUAL 0)
  message(FATAL_ERROR "${FSIM_FIXTURE} has no 'fsim-expect:' header")
endif()

# Every case's header lines come first: a header line after the header block
# (one separated from it by another line) would be a case never checked.
if("${line}\n${fixture_text}" MATCHES "fsim-expect(-run|-text)?:")
  message(FATAL_ERROR
    "${FSIM_FIXTURE}: a 'fsim-expect' line after the header block; "
    "the header lines of every case come first, one after another")
endif()
set(header "${case_line_1}")
if(case_count GREATER 1)
  foreach(case_index RANGE 1 ${case_count})
    if(NOT case_line_${case_index} MATCHES " lines=([0-9]+)-([0-9]+)( |$)")
      message(FATAL_ERROR "${FSIM_FIXTURE}: case ${case_index} of several has no lines=")
    endif()
    set(case_first_${case_index} "${CMAKE_MATCH_1}")
    set(case_last_${case_index} "${CMAKE_MATCH_2}")
    if(case_line_${case_index} MATCHES "after=")
      message(FATAL_ERROR "${FSIM_FIXTURE}: after= is for a file of one case")
    endif()
  endforeach()
endif()

get_filename_component(fixture_name "${FSIM_FIXTURE}" NAME_WE)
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
    "${fixture_name} was accepted at analysis; expected ${case_code_1}\n"
    "workspace: ${workspace}")
endif()

# The error reports of each case: case_errors_<index> holds its reports'
# codes (one list element per report). With one case, every report.
foreach(case_index RANGE 1 ${case_count})
  set(case_errors_${case_index} "")
  set(case_reports_${case_index} "")
endforeach()
set(outside "")
string(REPLACE ";" "," output_lines "${output}")
string(REPLACE "\n" ";" output_lines "${output_lines}")
foreach(output_line IN LISTS output_lines)
  if(NOT output_line MATCHES "(error|fatal)\\[([A-Z0-9-]+)\\]")
    continue()
  endif()
  set(severity "${CMAKE_MATCH_1}")
  set(code "${CMAKE_MATCH_2}")
  if(case_count EQUAL 1)
    continue()
  endif()
  set(owner 0)
  string(FIND "${output_line}" "${fixture_file}:" file_at)
  if(NOT file_at EQUAL -1)
    string(LENGTH "${fixture_file}:" file_length)
    math(EXPR file_at "${file_at} + ${file_length}")
    string(SUBSTRING "${output_line}" ${file_at} -1 position)
    if(position MATCHES "^([0-9]+):")
      set(report_line "${CMAKE_MATCH_1}")
      foreach(case_index RANGE 1 ${case_count})
        if(NOT report_line LESS case_first_${case_index}
            AND NOT report_line GREATER case_last_${case_index})
          set(owner ${case_index})
        endif()
      endforeach()
    endif()
  endif()
  if(owner EQUAL 0)
    string(APPEND outside "\n${output_line}")
  else()
    if(severity STREQUAL "error")
      list(APPEND case_errors_${owner} "${code}")
    endif()
    string(APPEND case_reports_${owner} "${output_line}\n")
  endif()
endforeach()

set(failures "")
foreach(case_index RANGE 1 ${case_count})
  set(expected "${case_code_${case_index}}")
  set(case_header "${case_line_${case_index}}")
  set(problem "")
  if(case_count EQUAL 1)
    # A file of one case: the whole output, as before several cases existed.
    set(expected_at -1)
    if(output MATCHES "error\\[${expected}\\]")
      set(expected_at 0)
    endif()
    string(REGEX MATCHALL "error\\[${expected}\\]" reports "${output}")
    list(LENGTH reports expected_count)
    string(REGEX MATCHALL "error\\[[A-Z0-9-]+\\]" reports "${output}")
    list(LENGTH reports report_count)
  else()
    list(FIND case_errors_${case_index} "${expected}" expected_at)
    list(LENGTH case_errors_${case_index} report_count)
    set(expected_count 0)
    foreach(code IN LISTS case_errors_${case_index})
      if(code STREQUAL expected)
        math(EXPR expected_count "${expected_count} + 1")
      endif()
    endforeach()
  endif()
  if(expected_at EQUAL -1)
    set(problem "failed without ${expected}")
  elseif(case_header MATCHES " once( |$)" AND NOT expected_count EQUAL 1)
    set(problem "reported ${expected} ${expected_count} times, expected once")
  elseif(case_header MATCHES " only( |$)" AND NOT report_count EQUAL 1)
    set(problem "reported ${report_count} errors, expected only ${expected}")
  endif()
  if(case_count EQUAL 1)
    set(case_reports "${output}")
  else()
    set(case_reports "${case_reports_${case_index}}")
  endif()
  if(problem STREQUAL "" AND case_header MATCHES " line=([0-9]+)( |$)")
    set(expected_line "${CMAKE_MATCH_1}")
    string(FIND "${case_reports}" "${fixture_file}:${expected_line}:" line_at)
    if(line_at EQUAL -1 OR NOT case_reports MATCHES
        "${fixture_name}\\${fixture_extension}:${expected_line}:[0-9]+: error\\[${expected}\\]")
      set(problem "did not report ${expected} at line ${expected_line}")
    endif()
  endif()
  if(problem STREQUAL "" AND NOT case_text_${case_index} STREQUAL "")
    string(FIND "${case_reports}" "${case_text_${case_index}}" text_at)
    if(text_at EQUAL -1)
      set(problem "reported ${expected} without '${case_text_${case_index}}'")
    endif()
  endif()
  if(NOT problem STREQUAL "")
    if(case_count EQUAL 1)
      message(FATAL_ERROR
        "${fixture_name} ${problem}:\n${output}\nworkspace: ${workspace}")
    endif()
    string(APPEND failures "\n== case ${case_index} ${expected}: ${problem}")
  endif()
endforeach()
if(NOT outside STREQUAL "")
  string(APPEND failures "\n== error reports outside every case's lines:${outside}")
endif()
if(NOT failures STREQUAL "")
  message(FATAL_ERROR
    "${fixture_name}: cases failed:${failures}\noutput:\n${output}\nworkspace: ${workspace}")
endif()
file(REMOVE_RECURSE "${workspace}")
