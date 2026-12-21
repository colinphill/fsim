# SPDX-License-Identifier: Apache-2.0
#
# Compiles a VHDL or SystemVerilog file once with `fsim compile` and, for
# each case its header names, requires `fsim elaborate` of the case's top to
# fail with the case's diagnostic code and text. The header is the file's
# first lines: per case one line, optionally followed by its text line:
#
#   // fsim-expect: <code> top=<module> [stage=compile] [std=<year>]
#                   [severity=fatal] [only]
#   // fsim-expect-text: <text the diagnostic must contain>
#
# With only, the diagnostic is the one error reported: no second error
# follows from it.
# With stage=compile the error belongs to `fsim compile` (a check the
# compile's own class specialization or analysis makes), which must fail
# with it instead; such a file has that one case. The diagnostic is an error
# unless severity=fatal names a fatal one (an assertion of severity failure
# that elaboration runs). The cases of one file name one standard. A file
# with several cases runs every case and, if any fails, fails naming each
# failing case's top.

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE OR NOT EXISTS "${FSIM_FIXTURE}")
  message(FATAL_ERROR "FSIM_FIXTURE must name an elaboration-error fixture")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FsimComplianceTops.cmake")


# The header, read line by line as text (a line may hold a semicolon).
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
set(compile_stage FALSE)
foreach(header_pass RANGE 1 1000)
  next_header_line(line)
  if(line MATCHES "fsim-expect: ([A-Z0-9-]+) top=([^ ]+)")
    math(EXPR case_count "${case_count} + 1")
    set(case_code_${case_count} "${CMAKE_MATCH_1}")
    set(case_top_${case_count} "${CMAKE_MATCH_2}")
    set(case_line_${case_count} "${line}")
    set(case_text_${case_count} "")
    set(case_standard "")
    if(line MATCHES " std=([0-9]+)")
      set(case_standard --standard "${CMAKE_MATCH_1}")
    endif()
    if(case_count GREATER 1 AND NOT "${case_standard}" STREQUAL "${standard_args}")
      message(FATAL_ERROR "${FSIM_FIXTURE}: all cases must name one standard")
    endif()
    set(standard_args ${case_standard})
    if(line MATCHES " stage=compile")
      set(compile_stage TRUE)
    endif()
  elseif(case_count GREATER 0 AND case_text_${case_count} STREQUAL ""
      AND line MATCHES "fsim-expect-text: (.+)$")
    set(case_text_${case_count} "${CMAKE_MATCH_1}")
  else()
    break()
  endif()
endforeach()
if(case_count EQUAL 0)
  message(FATAL_ERROR "${FSIM_FIXTURE} has no 'fsim-expect: <code> top=' header")
endif()
# Each case's top is a top of FsimComplianceTops.cmake's rule.
set(case_tops "")
foreach(case_index RANGE 1 ${case_count})
  list(APPEND case_tops "${case_top_${case_index}}")
endforeach()
fsim_compliance_check_tops("${FSIM_FIXTURE}" case_units ${case_tops})

# Every case's header lines come first: a header line after the header block
# (one separated from it by another line) would be a case never checked.
if("${line}\n${fixture_text}" MATCHES "fsim-expect(-run|-text)?:")
  message(FATAL_ERROR
    "${FSIM_FIXTURE}: a 'fsim-expect' line after the header block; "
    "the header lines of every case come first, one after another")
endif()
if(compile_stage AND case_count GREATER 1)
  message(FATAL_ERROR "${FSIM_FIXTURE}: a stage=compile case is the file's only case")
endif()

get_filename_component(fixture_name "${FSIM_FIXTURE}" NAME_WE)
get_filename_component(fixture_file "${FSIM_FIXTURE}" NAME)
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace
  "${CMAKE_CURRENT_BINARY_DIR}/fsim-elaboration-${fixture_name}-${workspace_id}")
file(MAKE_DIRECTORY "${workspace}")
file(COPY_FILE "${FSIM_FIXTURE}" "${workspace}/${fixture_file}")
execute_process(
  COMMAND "${FSIM_EXECUTABLE}" compile -q ${standard_args} "${fixture_file}"
  WORKING_DIRECTORY "${workspace}"
  RESULT_VARIABLE result
  OUTPUT_VARIABLE compile_output
  ERROR_VARIABLE compile_output)
if(compile_stage)
  if(result STREQUAL "0")
    message(FATAL_ERROR
      "${fixture_name} was accepted at compile; expected ${case_code_1}\n"
      "workspace: ${workspace}")
  endif()
elseif(NOT result STREQUAL "0")
  message(FATAL_ERROR
    "${fixture_name} failed to compile:\n${compile_output}\nworkspace: ${workspace}")
endif()

set(failures "")
foreach(case_index RANGE 1 ${case_count})
  set(expected "${case_code_${case_index}}")
  set(top "${case_top_${case_index}}")
  set(first "${case_line_${case_index}}")
  set(expected_text "${case_text_${case_index}}")
  set(severity error)
  if(first MATCHES " severity=fatal")
    set(severity fatal)
  endif()
  set(problem "")
  if(compile_stage)
    set(output "${compile_output}")
  else()
    execute_process(
      COMMAND "${FSIM_EXECUTABLE}" elaborate "${top}"
      WORKING_DIRECTORY "${workspace}"
      RESULT_VARIABLE result
      OUTPUT_VARIABLE output
      ERROR_VARIABLE output)
    if(result STREQUAL "0")
      set(problem "was accepted at elaboration; expected ${expected}")
    endif()
  endif()
  if(NOT problem STREQUAL "")
  elseif(NOT output MATCHES "${severity}\\[${expected}\\]")
    set(problem "failed without ${severity}[${expected}]:\n${output}")
  elseif(first MATCHES " only( |$)")
    string(REGEX MATCHALL "(error|fatal)\\[[A-Z0-9-]+\\]" reports "${output}")
    list(LENGTH reports report_count)
    if(NOT report_count EQUAL 1)
      set(problem "reported ${report_count} errors, expected only ${severity}[${expected}]:\n${output}")
    endif()
  endif()
  if(problem STREQUAL "" AND NOT expected_text STREQUAL "")
    string(FIND "${output}" "${expected_text}" text_at)
    if(text_at EQUAL -1)
      set(problem "reported ${expected} without '${expected_text}':\n${output}")
    endif()
  endif()
  if(NOT problem STREQUAL "")
    if(case_count EQUAL 1)
      message(FATAL_ERROR "${fixture_name} ${problem}\nworkspace: ${workspace}")
    endif()
    string(APPEND failures "\n== case ${case_index} ${top}: ${problem}")
  endif()
endforeach()
if(NOT failures STREQUAL "")
  message(FATAL_ERROR
    "${fixture_name}: cases failed:${failures}\nworkspace: ${workspace}")
endif()
file(REMOVE_RECURSE "${workspace}")
