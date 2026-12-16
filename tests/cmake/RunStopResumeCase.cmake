# SPDX-License-Identifier: Apache-2.0
#
# STOP inside nested subprogram programs (IEEE 1076-2008 16.5), resumed: the
# design (tests/fixtures/stop_resume/bf_stop_in_subprogram.vhd) reaches
# std.env.STOP four times inside directly run programs of a package (owner
# Q-H4-OWNER-3: such a program runs directly and parks at the STOP on a
# thread), the last two right after a TextIO LINE was built. A Tcl session
# runs it five times (four pauses, then the end) on
# FSIM_ENGINE; the processes must go on after each STOP with every value of
# the calls in progress, as on the interpreter.

include("${CMAKE_CURRENT_LIST_DIR}/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE OR NOT EXISTS "${FSIM_FIXTURE}")
  message(FATAL_ERROR "FSIM_FIXTURE must name the VHDL fixture")
endif()
if(NOT DEFINED FSIM_ENGINE)
  message(FATAL_ERROR "FSIM_ENGINE must name the engine")
endif()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace "${CMAKE_CURRENT_BINARY_DIR}/fsim-stop-resume-${workspace_id}")
fsim_test_workspace("${workspace}")
get_filename_component(fixture_file "${FSIM_FIXTURE}" NAME)
file(COPY_FILE "${FSIM_FIXTURE}" "${workspace}/${fixture_file}")

function(run_step step)
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${workspace}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "${step} failed (${result}):\n${output}\nworkspace: ${workspace}")
  endif()
  set(step_output "${output}" PARENT_SCOPE)
endfunction()

# FSIM_TOP, FSIM_RUNS and FSIM_EXPECTED (a list) name another fixture's top,
# its number of fsim::run calls and the texts its output must hold.
if(NOT DEFINED FSIM_TOP)
  set(FSIM_TOP bf_stop_in_subprogram)
  set(FSIM_RUNS 5)
  set(FSIM_EXPECTED "second acc=1011" "first acc=909 total=18405" "note one" "note two"
    ": PASS")
endif()
set(runs)
foreach(index RANGE 1 ${FSIM_RUNS})
  list(APPEND runs -c "fsim::run")
endforeach()
run_step(compile compile -q --standard 2008 "${fixture_file}")
run_step(elaborate elaborate -q "work.${FSIM_TOP}")
run_step(run tcl --engine "${FSIM_ENGINE}" ${runs})
foreach(expected IN LISTS FSIM_EXPECTED)
  string(FIND "${step_output}" "${expected}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "missing '${expected}':\n${step_output}\nworkspace: ${workspace}")
  endif()
endforeach()
if(step_output MATCHES "(error|fatal|failure)\\[")
  message(FATAL_ERROR "the run reported an error:\n${step_output}\nworkspace: ${workspace}")
endif()
file(REMOVE_RECURSE "${workspace}")
