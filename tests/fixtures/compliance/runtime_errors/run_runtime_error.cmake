# SPDX-License-Identifier: Apache-2.0
#
# Compiles a file once and, for each case its header names, elaborates the
# case's top and requires `fsim simulate` on the engine FSIM_ENGINE to fail
# with a run-time error whose text contains the case's text. The header is
# the file's first lines, one pair per case (all cases of one standard):
#
#   // fsim-expect-run: top=<module> std=<standard>
#   // fsim-expect-text: <text the error must contain>
#
# A file with several cases runs every case and, if any fails, fails naming
# each failing case's top.

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE OR NOT EXISTS "${FSIM_FIXTURE}")
  message(FATAL_ERROR "FSIM_FIXTURE must name a run-time error fixture")
endif()
if(NOT DEFINED FSIM_ENGINE)
  set(FSIM_ENGINE interpreter)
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
set(standard "")
foreach(header_pass RANGE 1 1000)
  next_header_line(first)
  if(NOT first MATCHES "fsim-expect-run: top=([^ ]+) std=([0-9]+)")
    break()
  endif()
  set(case_top "${CMAKE_MATCH_1}")
  if(NOT standard STREQUAL "" AND NOT standard STREQUAL CMAKE_MATCH_2)
    message(FATAL_ERROR "${FSIM_FIXTURE}: all cases must name one standard")
  endif()
  set(standard "${CMAKE_MATCH_2}")
  next_header_line(second)
  if(NOT second MATCHES "fsim-expect-text: (.+)$")
    message(FATAL_ERROR
      "${FSIM_FIXTURE}: case top=${case_top} has no 'fsim-expect-text:' line")
  endif()
  math(EXPR case_count "${case_count} + 1")
  set(case_top_${case_count} "${case_top}")
  set(case_text_${case_count} "${CMAKE_MATCH_1}")
endforeach()
if(case_count EQUAL 0)
  message(FATAL_ERROR "${FSIM_FIXTURE} has no 'fsim-expect-run: top= std=' header")
endif()
# Each case's top is a top of FsimComplianceTops.cmake's rule.
set(case_tops "")
foreach(case_index RANGE 1 ${case_count})
  list(APPEND case_tops "${case_top_${case_index}}")
endforeach()
fsim_compliance_check_tops("${FSIM_FIXTURE}" case_units ${case_tops})

# Every case's header lines come first: a header line after the header block
# (one separated from it by another line) would be a case never checked.
if("${first}\n${fixture_text}" MATCHES "fsim-expect(-run|-text)?:")
  message(FATAL_ERROR
    "${FSIM_FIXTURE}: a 'fsim-expect' line after the header block; "
    "the header lines of every case come first, one after another")
endif()

get_filename_component(fixture_name "${FSIM_FIXTURE}" NAME_WE)
get_filename_component(fixture_file "${FSIM_FIXTURE}" NAME)
get_filename_component(fixture_extension "${FSIM_FIXTURE}" EXT)
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace
  "${CMAKE_CURRENT_BINARY_DIR}/fsim-runtime-error-${fixture_name}-${FSIM_ENGINE}-${workspace_id}")
file(MAKE_DIRECTORY "${workspace}")
file(COPY_FILE "${FSIM_FIXTURE}" "${workspace}/${fixture_file}")
execute_process(
  COMMAND "${FSIM_EXECUTABLE}" compile -q --standard "${standard}" "${fixture_file}"
  WORKING_DIRECTORY "${workspace}"
  RESULT_VARIABLE result
  OUTPUT_VARIABLE output
  ERROR_VARIABLE output)
if(NOT result STREQUAL "0")
  message(FATAL_ERROR
    "${fixture_name} failed at compile:\n${output}\nworkspace: ${workspace}")
endif()

set(failures "")
foreach(case_index RANGE 1 ${case_count})
  set(top "${case_top_${case_index}}")
  set(expected_text "${case_text_${case_index}}")
  set(problem "")
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" elaborate -q --top "${top}"
    WORKING_DIRECTORY "${workspace}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
  if(NOT result STREQUAL "0")
    set(problem "failed at elaborate:\n${output}")
  else()
    execute_process(
      COMMAND "${FSIM_EXECUTABLE}" simulate --engine "${FSIM_ENGINE}"
      WORKING_DIRECTORY "${workspace}"
      RESULT_VARIABLE result
      OUTPUT_VARIABLE output
      ERROR_VARIABLE output)
    string(FIND "${output}" "${expected_text}" text_at)
    if(result STREQUAL "0" AND NOT output MATCHES "(error|failure|fatal)\\[")
      set(problem "ran without a run-time error on ${FSIM_ENGINE}:\n${output}")
    elseif(text_at EQUAL -1)
      set(problem "failed on ${FSIM_ENGINE} without '${expected_text}':\n${output}")
    # A VHDL language check fails on one channel, FSIM-RUN-CHECK, never as an
    # internal interpreter error, and no diagnostic carries the internal
    # process and instruction (F-K-V174, F-K-V177).
    elseif(fixture_extension STREQUAL ".vhd"
        AND output MATCHES "FSIM-RUN-0001|SimIR process [0-9]+, instruction")
      set(problem "reported an internal error form on ${FSIM_ENGINE}:\n${output}")
    elseif(output MATCHES "(^|\n)PASS(\r?\n|$)")
      set(problem "reached PASS on ${FSIM_ENGINE} after the error:\n${output}")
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
