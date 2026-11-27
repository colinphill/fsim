# SPDX-License-Identifier: Apache-2.0
#
# The compiler-phase trace channels (docs/trace-channels.md) on one VHDL
# design: FSIM_TRACE selects vhdl-overload and vhdl-box-default (and one name
# that is no channel), FSIM_TRACE_FILE collects the records. The design,
# tests/fixtures/trace_channels/trace_channels.vhd, leaves a formal generic
# function TWICE to its box default (6.5.6.2) with two TWICE visible, and
# calls a function MAKE overloaded on its result type alone in two contexts
# (12.5). The run must still pass; the file
# must hold the box-default decisions and overload choices, and no record of
# a channel that was not selected; the unknown name warns once.

include("${CMAKE_CURRENT_LIST_DIR}/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE OR NOT EXISTS "${FSIM_FIXTURE}")
  message(FATAL_ERROR "FSIM_FIXTURE must name the VHDL fixture")
endif()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace "${CMAKE_CURRENT_BINARY_DIR}/fsim-trace-channels-${workspace_id}")
fsim_test_workspace("${workspace}")
get_filename_component(fixture_file "${FSIM_FIXTURE}" NAME)
file(COPY_FILE "${FSIM_FIXTURE}" "${workspace}/${fixture_file}")
set(trace_file "${workspace}/trace.log")

# Inherited by every fsim step.
set(ENV{FSIM_TRACE} "vhdl-overload, vhdl-box-default,no-such-channel")
set(ENV{FSIM_TRACE_FILE} "${trace_file}")

function(run_step step)
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${workspace}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR
      "trace channels: ${step} failed (${result}):\n${output}\n"
      "workspace: ${workspace}")
  endif()
  set(step_output "${output}" PARENT_SCOPE)
endfunction()

run_step(compile compile -q --standard 2019 "${fixture_file}")
set(compile_output "${step_output}")
run_step(elaborate elaborate -q --no-aot --top "trace_channels(t)")
run_step(simulate simulate --engine interpreter)
if(NOT step_output MATCHES "(^|\n|: )PASS(\r?\n|$)")
  message(FATAL_ERROR
    "trace channels: the design did not print PASS:\n${step_output}\n"
    "workspace: ${workspace}")
endif()

# One warning line naming the unknown name and the valid ones.
set(warning_text "fsim-trace: warning: FSIM_TRACE names no channel 'no-such-channel'")
string(FIND "${compile_output}" "${warning_text}" warning_at)
if(warning_at EQUAL -1
    OR NOT compile_output MATCHES "valid names: all, vhdl-lookup, vhdl-overload")
  message(FATAL_ERROR
    "trace channels: compile did not warn about the unknown channel:\n"
    "${compile_output}\nworkspace: ${workspace}")
endif()

if(NOT EXISTS "${trace_file}")
  message(FATAL_ERROR "trace channels: no FSIM_TRACE_FILE was written\nworkspace: ${workspace}")
endif()
file(STRINGS "${trace_file}" records)
set(box_defaults 0)
set(integer_make 0)
set(boolean_make 0)
foreach(record IN LISTS records)
  if(NOT record MATCHES "^fsim-trace (vhdl-overload|vhdl-box-default) [^ ]+:[0-9]+:[0-9]+: ")
    message(FATAL_ERROR
      "trace channels: a record of a channel not selected, or not in the "
      "record format:\n${record}\nworkspace: ${workspace}")
  endif()
  # The box default of TWICE at the instance (line 41): the INTEGER TWICE
  # (line 23) of the two visible.
  if(record MATCHES "^fsim-trace vhdl-box-default [^ ]*${fixture_file}:41:3: the box default of formal generic subprogram 'twice' of 'child': chose 'twice' declared at [^ ]*${fixture_file}:23:3 \\(2 visible candidates\\)$")
    math(EXPR box_defaults "${box_defaults} + 1")
  endif()
  # v := make (line 48) and b := make (line 49): the context's type chooses.
  if(record MATCHES "^fsim-trace vhdl-overload [^ ]*${fixture_file}:48:10: 'make' chose make \\(\\) return INTEGER among 2 interpretations \\(1 fit type INTEGER; least cost [0-9]+\\)$")
    math(EXPR integer_make "${integer_make} + 1")
  endif()
  if(record MATCHES "^fsim-trace vhdl-overload [^ ]*${fixture_file}:49:10: 'make' chose make \\(\\) return BOOLEAN among 2 interpretations \\(1 fit type BOOLEAN; least cost [0-9]+\\)$")
    math(EXPR boolean_make "${boolean_make} + 1")
  endif()
endforeach()
if(NOT box_defaults EQUAL 1 OR NOT integer_make EQUAL 1 OR NOT boolean_make EQUAL 1)
  file(READ "${trace_file}" trace_text)
  message(FATAL_ERROR
    "trace channels: expected one box-default and two overload records "
    "(found ${box_defaults}, ${integer_make}, ${boolean_make}):\n${trace_text}\n"
    "workspace: ${workspace}")
endif()

fsim_test_workspace_cleanup()
