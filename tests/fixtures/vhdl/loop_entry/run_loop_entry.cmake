# SPDX-License-Identifier: Apache-2.0
#
# Loop entry (the v4 kernel's on-stack hand-over): a VHDL process whose
# native code is compiled while its first activation runs on bytecode goes
# on in that code at a loop header (CompiledBody::resume_entries,
# execute_body, run_behavioral_code). loop_entry.vhd runs long loops in one
# activation: inside a called procedure, over an access-type list, and over
# elements left 'U'; loop_entry.expected is nvc 1.23.1's and xsim 2025.2's
# output.
#
# Each kernel run is the first in a new workspace (its code compiles during
# the run, never from a cache). The kernel and verified runs compile a lazy
# template on its request and wait for it (FSIM_STATIC_KERNEL_SYNC_LAZY), so
# the hand-over at a loop header never depends on how fast the machine
# compiles (CI r24e: a 224 ms compile outlived a 93 ms activation):
#   - the interpreter, and the kernel, report the expected lines;
#   - the kernel's run continues in native code at a loop header at least
#     once (FSIM_PROFILE_KERNEL's "runs continued in native code at a loop
#     header" count);
#   - with FSIM_STATIC_KERNEL_LOOP_ENTRY=0 it never does, with the same
#     lines (the count above is this path's);
#   - FSIM_KERNEL_VERIFY replays the thread's activations (verified_thread_runs
#     > 0) with the same lines.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE_DIR OR NOT IS_DIRECTORY "${FSIM_FIXTURE_DIR}")
  message(FATAL_ERROR "FSIM_FIXTURE_DIR must name the loop_entry fixture directory")
endif()
foreach(variable IN ITEMS FSIM_STATIC_KERNEL FSIM_KERNEL_VERIFY FSIM_PROFILE_PHASES
    FSIM_PROFILE_KERNEL FSIM_VERIFY_ARTIFACT FSIM_STATIC_KERNEL_LOOP_ENTRY
    FSIM_STATIC_KERNEL_LAZY_RUNS)
  unset(ENV{${variable}})
endforeach()

file(READ "${FSIM_FIXTURE_DIR}/loop_entry.expected" expected)
string(STRIP "${expected}" expected)

# run_case(NAME ENGINE [ENV=VALUE...]): a new workspace, compiled and
# elaborated, then one simulation; NAME_reports (sorted report lines) and
# NAME_stderr.
function(run_case NAME ENGINE)
  string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
  set(case_dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-loop-entry-${NAME}-${workspace_id}")
  fsim_test_workspace("${case_dir}")
  file(COPY_FILE "${FSIM_FIXTURE_DIR}/loop_entry.vhd" "${case_dir}/loop_entry.vhd")
  foreach(step IN ITEMS "compile;-q;--standard;2008;loop_entry.vhd"
      "elaborate;-q;work.loop_entry;--no-aot")
    execute_process(COMMAND "${FSIM_EXECUTABLE}" ${step}
      WORKING_DIRECTORY "${case_dir}" RESULT_VARIABLE result
      OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
    if(NOT "${result}" STREQUAL "0")
      message(FATAL_ERROR "${NAME}: ${step} failed (${result})\n${stdout}\n${stderr}\nworkspace: ${case_dir}")
    endif()
  endforeach()
  foreach(setting IN LISTS ARGN)
    string(REGEX MATCH "^([A-Z_0-9]+)=(.*)$" unused "${setting}")
    set(ENV{${CMAKE_MATCH_1}} "${CMAKE_MATCH_2}")
  endforeach()
  execute_process(COMMAND "${FSIM_EXECUTABLE}" simulate --engine ${ENGINE}
    WORKING_DIRECTORY "${case_dir}" RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
  foreach(setting IN LISTS ARGN)
    string(REGEX MATCH "^([A-Z_0-9]+)=" unused "${setting}")
    unset(ENV{${CMAKE_MATCH_1}})
  endforeach()
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "${NAME}: simulate failed (${result})\n${stdout}\n${stderr}\nworkspace: ${case_dir}")
  endif()
  string(REGEX MATCHALL "note\\[FSIM-HDL-REPORT\\]: [^\n]*" reports "${stdout}\n${stderr}")
  list(TRANSFORM reports REPLACE "^note\\[FSIM-HDL-REPORT\\]: " "")
  list(SORT reports)
  list(JOIN reports "\n" reports)
  if(NOT reports STREQUAL expected)
    message(FATAL_ERROR "${NAME}: reports differ\nexpected:\n${expected}\nactual:\n${reports}\nworkspace: ${case_dir}")
  endif()
  set(${NAME}_stderr "${stderr}" PARENT_SCOPE)
endfunction()

set(loop_header_count "count ([0-9]+) runs continued in native code at a loop header")

run_case(interpreter interpreter)

run_case(kernel v4 FSIM_PROFILE_KERNEL=1 FSIM_STATIC_KERNEL_SYNC_LAZY=1)
if(NOT kernel_stderr MATCHES "${loop_header_count}" OR "${CMAKE_MATCH_1}" EQUAL 0)
  message(FATAL_ERROR "kernel: the run never continued in native code at a loop header\n${kernel_stderr}")
endif()

run_case(off v4 FSIM_PROFILE_KERNEL=1 FSIM_STATIC_KERNEL_LOOP_ENTRY=0)
if(off_stderr MATCHES "${loop_header_count}")
  message(FATAL_ERROR "off: FSIM_STATIC_KERNEL_LOOP_ENTRY=0 still continued at a loop header\n${off_stderr}")
endif()

run_case(verified v4 FSIM_PROFILE_KERNEL=1 FSIM_KERNEL_VERIFY=1
  FSIM_STATIC_KERNEL_SYNC_LAZY=1)
if(NOT verified_stderr MATCHES "verified_thread_runs=([0-9]+)" OR "${CMAKE_MATCH_1}" EQUAL 0)
  message(FATAL_ERROR "verified: FSIM_KERNEL_VERIFY replayed no thread activation\n${verified_stderr}")
endif()
