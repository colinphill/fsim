# SPDX-License-Identifier: Apache-2.0
#
# Guards of the test runners' file checks (test corpus consolidation,
# 2026-12-20). Each guard derives its input in the build tree, so the guards
# add no test file, then runs the runner FSIM_RUNNER on it; the test passes
# when the runner fails with the message its PASS_REGULAR_EXPRESSION names.
#
#   GUARD_MODE=blank_line: FSIM_FIXTURE with an empty line inserted after line
#     GUARD_LINE; a case header after it must fail the file, not go unchecked.
#   GUARD_MODE=drop_top: FSIM_FIXTURE with its header's last top= removed; the
#     section of that top must fail the file, not be compiled and never run.
#   GUARD_MODE=replace: FSIM_FIXTURE with the text GUARD_FROM, found exactly
#     once, replaced by GUARD_TO, then GUARD_FROM_2 by GUARD_TO_2 when given
#     (a top named twice, a top declared in two sections, a section declaring
#     two tops, one top with sections).
#   GUARD_MODE=fatal_report: a two-case analysis file whose stand-in compiler
#     reports fatal[CODE] in case 1 and error[CODE] in case 2; case 1 must
#     fail (only error reports meet a case's code), case 2 must pass.

# The driver's policies stay its own: the runner, included at the end, runs
# with the policies it has when ctest runs it directly with -P.
cmake_policy(PUSH)
cmake_policy(SET CMP0007 NEW)  # empty lines stay list elements
if(NOT DEFINED FSIM_RUNNER OR NOT EXISTS "${FSIM_RUNNER}")
  message(FATAL_ERROR "FSIM_RUNNER must name the runner script")
endif()
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef guard_id)
set(guard_dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-runner-guard-${GUARD_MODE}-${guard_id}")
file(MAKE_DIRECTORY "${guard_dir}")

if(GUARD_MODE STREQUAL "blank_line" OR GUARD_MODE STREQUAL "drop_top"
   OR GUARD_MODE STREQUAL "replace")
  get_filename_component(guard_name "${FSIM_FIXTURE}" NAME)
  file(READ "${FSIM_FIXTURE}" guard_text)
  string(REPLACE ";" "<semicolon>" guard_text "${guard_text}")
  string(REPLACE "\n" ";" guard_lines "${guard_text}")
  if(GUARD_MODE STREQUAL "blank_line")
    list(INSERT guard_lines ${GUARD_LINE} "")
  elseif(GUARD_MODE STREQUAL "replace")
    foreach(guard_pair IN ITEMS "" _2)
      if(guard_pair STREQUAL "_2" AND NOT DEFINED GUARD_FROM_2)
        break()
      endif()
      string(REPLACE ";" "<semicolon>" guard_from "${GUARD_FROM${guard_pair}}")
      string(REPLACE ";" "<semicolon>" guard_to "${GUARD_TO${guard_pair}}")
      string(FIND "${guard_text}" "${guard_from}" guard_first)
      string(FIND "${guard_text}" "${guard_from}" guard_last REVERSE)
      if(guard_first EQUAL -1 OR NOT guard_first EQUAL guard_last)
        message(FATAL_ERROR "guard: '${GUARD_FROM${guard_pair}}' is not in ${FSIM_FIXTURE} exactly once")
      endif()
      string(REPLACE "${guard_from}" "${guard_to}" guard_text "${guard_text}")
    endforeach()
    string(REPLACE "\n" ";" guard_lines "${guard_text}")
  else()
    list(GET guard_lines 0 guard_header)
    # the last top= of the header (the greedy first group ends before it)
    string(REGEX REPLACE "^(.*) top=[^ ]+(.*)$" "\\1\\2" guard_shorter "${guard_header}")
    if(guard_shorter STREQUAL guard_header)
      message(FATAL_ERROR "guard: no top= to remove in '${guard_header}'")
    endif()
    list(REMOVE_AT guard_lines 0)
    list(INSERT guard_lines 0 "${guard_shorter}")
  endif()
  string(REPLACE ";" "\n" guard_text "${guard_lines}")
  string(REPLACE "<semicolon>" ";" guard_text "${guard_text}")
  file(WRITE "${guard_dir}/${guard_name}" "${guard_text}")
  get_filename_component(guard_source_dir "${FSIM_FIXTURE}" DIRECTORY)
  get_filename_component(guard_stem "${FSIM_FIXTURE}" NAME_WE)
  if(EXISTS "${guard_source_dir}/${guard_stem}.expected-errors")
    file(COPY_FILE "${guard_source_dir}/${guard_stem}.expected-errors"
      "${guard_dir}/${guard_stem}.expected-errors")
  endif()
  set(FSIM_FIXTURE "${guard_dir}/${guard_name}")
elseif(GUARD_MODE STREQUAL "fatal_report")
  file(WRITE "${guard_dir}/fatal_cases.vhd"
    "-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=3-4\n"
    "-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=5-6\n"
    "-- case 1\n"
    "\n"
    "-- case 2\n"
    "\n")
  file(WRITE "${guard_dir}/fsim"
    "#!/bin/sh\n"
    "echo 'fatal_cases.vhd:3:1: fatal[FSIM-VHDL-TYPE-001]: planted fatal report' >&2\n"
    "echo 'fatal_cases.vhd:5:1: error[FSIM-VHDL-TYPE-001]: planted error report' >&2\n"
    "exit 1\n")
  file(CHMOD "${guard_dir}/fsim" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  set(FSIM_EXECUTABLE "${guard_dir}/fsim")
  set(FSIM_FIXTURE "${guard_dir}/fatal_cases.vhd")
else()
  message(FATAL_ERROR "guard: unknown GUARD_MODE '${GUARD_MODE}'")
endif()

cmake_policy(POP)
include("${FSIM_RUNNER}")
