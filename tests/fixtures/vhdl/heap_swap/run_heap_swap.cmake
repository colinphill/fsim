# SPDX-License-Identifier: Apache-2.0
#
# A protected method passing its object's heap to a package procedure that
# allocates in it (a program taking its invoker's heap, SubprogramRecord::
# caller_heaps) runs in place (audit r19 F2): the object's heap is kernel
# dynamic storage (FSIM_STATIC_KERNEL_PROGRAM_HEAPS, on by default since
# owner Q-R19-1, 12-17) whose header the call trades with the callee's,
# instead of the helper copying the heap in and out at each of the 25,000
# calls (time quadratic in the heap). Checked: nvc 1.23.1's line
# "s=174988 d=12500" on both engines; with program heaps on (by default and
# with =1) the kernel's call sites swap containers and the helper runs no
# call of put -> push; with =0 the helper does (the count above is this
# path's).
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
foreach(variable IN ITEMS FSIM_STATIC_KERNEL FSIM_KERNEL_VERIFY FSIM_PROFILE_KERNEL
    FSIM_PROFILE_PHASES FSIM_STATIC_KERNEL_PROGRAM_HEAPS FSIM_STATIC_KERNEL_SYNC_LAZY)
  unset(ENV{${variable}})
endforeach()
set(expected "s=174988 d=12500")

function(run_case NAME ENGINE)
  string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-heap-swap-${NAME}-${workspace_id}")
  fsim_test_workspace("${dir}")
  foreach(setting IN LISTS ARGN)
    string(REGEX MATCH "^([A-Z_0-9]+)=(.*)$" unused "${setting}")
    set(ENV{${CMAKE_MATCH_1}} "${CMAKE_MATCH_2}")
  endforeach()
  foreach(step IN ITEMS "compile;-q;--standard;2008;${CMAKE_CURRENT_LIST_DIR}/heap_swap.vhd"
      "elaborate;-q;work.heap_swap" "simulate;--engine;${ENGINE}")
    execute_process(COMMAND "${FSIM_EXECUTABLE}" ${step}
      WORKING_DIRECTORY "${dir}" RESULT_VARIABLE result
      OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
    if(NOT "${result}" STREQUAL "0")
      message(FATAL_ERROR "${NAME}: ${step} failed (${result})\n${stdout}\n${stderr}\nworkspace: ${dir}")
    endif()
  endforeach()
  foreach(setting IN LISTS ARGN)
    string(REGEX MATCH "^([A-Z_0-9]+)=" unused "${setting}")
    unset(ENV{${CMAKE_MATCH_1}})
  endforeach()
  if(NOT "${stdout}\n${stderr}" MATCHES "note\\[FSIM-HDL-REPORT\\]: ${expected}")
    message(FATAL_ERROR "${NAME}: expected '${expected}'\n${stdout}\n${stderr}\nworkspace: ${dir}")
  endif()
  set(${NAME}_stderr "${stderr}" PARENT_SCOPE)
endfunction()

run_case(interpreter interpreter)
# (FSIM_STATIC_KERNEL_SYNC_LAZY=1: the call sites' count needs the native
# unit, which a loaded machine may compile only after the run ends; owner
# 12-17, gate r22.)
run_case(kernel v4 FSIM_PROFILE_KERNEL=1 FSIM_STATIC_KERNEL_PROGRAM_HEAPS=1
  FSIM_STATIC_KERNEL_SYNC_LAZY=1)
# FSIM_TEST_BYTECODE_ONLY=1: the gate's bytecode lane holds every template
# on the bytecode tier, where no native call site exists to trade headers:
# the lines are checked, the native call sites' counts are not (as
# contextual-subprograms skips its native-unit pins).
if("$ENV{FSIM_TEST_BYTECODE_ONLY}" STREQUAL "1")
  run_case(off v4 FSIM_STATIC_KERNEL_PROGRAM_HEAPS=0)
  return()
endif()
if(NOT kernel_stderr MATCHES "count [0-9]+ native program call sites swapping containers")
  message(FATAL_ERROR "kernel: no call site swaps containers\n${kernel_stderr}")
endif()
run_case(default v4 FSIM_PROFILE_KERNEL=1 FSIM_STATIC_KERNEL_SYNC_LAZY=1)
if(NOT default_stderr MATCHES "count [0-9]+ native program call sites swapping containers")
  message(FATAL_ERROR "default: no call site swaps containers\n${default_stderr}")
endif()
# (CMAKE_MATCH_1 is read in an if() after the MATCHES: an if() expands its
# variables before it evaluates.)
set(helper_calls 0)
if(kernel_stderr MATCHES "subprogram 1\\) call=[0-9]+ helper=([0-9]+)[^\n]*refused=container_actuals")
  set(helper_calls "${CMAKE_MATCH_1}")
endif()
if(helper_calls GREATER 100)
  message(FATAL_ERROR "kernel: the helper ran put -> push ${helper_calls} times\n${kernel_stderr}")
endif()
run_case(off v4 FSIM_PROFILE_KERNEL=1 FSIM_STATIC_KERNEL_PROGRAM_HEAPS=0)
set(helper_calls 0)
if(off_stderr MATCHES "subprogram 1\\) call=[0-9]+ helper=([0-9]+)[^\n]*refused=container_actuals")
  set(helper_calls "${CMAKE_MATCH_1}")
endif()
if(helper_calls LESS 1000)
  message(FATAL_ERROR "off: put -> push did not take the helper with program heaps off\n${off_stderr}")
endif()
