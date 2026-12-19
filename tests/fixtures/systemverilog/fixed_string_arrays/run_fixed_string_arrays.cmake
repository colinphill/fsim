# SPDX-License-Identifier: Apache-2.0
#
# Module-level fixed-size arrays of strings, which the kernel holds as its
# own storage (I6-2-P1 moved the planner rule they share with VHDL protected
# STRING fields): the fixture's values with the reference interpreter, with
# every body compiled before it first runs and the generated code checked
# by LLVM's verifier (KF-1219-10: an out-of-range read stored through an
# address of the in-range branch), under kernel verification, with the
# default tiers and twice in one workspace.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
foreach(variable IN ITEMS FSIM_STATIC_KERNEL FSIM_KERNEL_VERIFY FSIM_STATIC_KERNEL_VERIFY
    FSIM_PROFILE_KERNEL FSIM_PROFILE_KERNEL_PLAN FSIM_STATIC_KERNEL_SYNC_LAZY
    FSIM_STATIC_KERNEL_LAZY_RUNS FSIM_STATIC_KERNEL_TEST_DEOPT)
  unset(ENV{${variable}})
endforeach()
set(source "${CMAKE_CURRENT_LIST_DIR}/fixed_string_arrays.sv")

function(run_case NAME ENGINE RUNS)
  string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-fixed-string-arrays-${NAME}-${workspace_id}")
  fsim_test_workspace("${dir}")
  foreach(setting IN LISTS ARGN)
    string(REGEX MATCH "^([A-Z_0-9]+)=(.*)$" unused "${setting}")
    set(ENV{${CMAKE_MATCH_1}} "${CMAKE_MATCH_2}")
  endforeach()
  foreach(step IN ITEMS "compile;-q;${source}" "elaborate;-q;work.fixed_string_arrays")
    execute_process(COMMAND "${FSIM_EXECUTABLE}" ${step}
      WORKING_DIRECTORY "${dir}" RESULT_VARIABLE result
      OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
    if(NOT "${result}" STREQUAL "0")
      message(FATAL_ERROR "${NAME}: ${step} failed (${result})\n${stdout}\n${stderr}")
    endif()
  endforeach()
  foreach(run RANGE 1 ${RUNS})
    execute_process(COMMAND "${FSIM_EXECUTABLE}" simulate --engine ${ENGINE}
      WORKING_DIRECTORY "${dir}" RESULT_VARIABLE result
      OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
    if(NOT "${result}" STREQUAL "0" OR NOT "${stdout}" MATCHES "(^|\n)PASS\n"
        OR NOT "${stdout}" MATCHES "outside \\[\\] \\[\\] \\[\\|zerothree\\]"
        OR "${stdout}\n${stderr}" MATCHES "FAIL|does not dominate")
      message(FATAL_ERROR "${NAME}: run ${run} failed (${result})\n${stdout}\n${stderr}")
    endif()
  endforeach()
  foreach(setting IN LISTS ARGN)
    string(REGEX MATCH "^([A-Z_0-9]+)=" unused "${setting}")
    unset(ENV{${CMAKE_MATCH_1}})
  endforeach()
  set(${NAME}_stderr "${stderr}" PARENT_SCOPE)
endfunction()

run_case(interpreter interpreter 1)
run_case(kernel v4 1 FSIM_STATIC_KERNEL_SYNC_LAZY=1 FSIM_STATIC_KERNEL_LAZY_RUNS=0
  FSIM_STATIC_KERNEL_VERIFY=1 FSIM_PROFILE_KERNEL_PLAN=1)
if(NOT kernel_stderr MATCHES "\\.untouched storage=dynamic")
  message(FATAL_ERROR "kernel: the string arrays are not kernel storage\n${kernel_stderr}")
endif()
run_case(verify v4 1 FSIM_KERNEL_VERIFY=1 FSIM_STATIC_KERNEL_SYNC_LAZY=1
  FSIM_STATIC_KERNEL_LAZY_RUNS=0)
run_case(default v4 1)
run_case(twice v4 2)
