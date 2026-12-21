# SPDX-License-Identifier: Apache-2.0
#
# Slices with run-time bounds and whole-array assignments of a subprogram's
# arrays with run-time index ranges (an alias of an unconstrained formal, a
# local sized from its arguments): the kernel runs them on its own arrays
# (closure audit item 8) instead of handing them to the reference's
# operations. The compliance fixture bf_vhdl_shaped_slice_assign (a top of the
# compliance topic file vhdl2008_shaped.vhd) checks the
# values (nvc PASS); this test makes sure the kernel's own operations are
# what runs: with every program compiled before it first runs, no VHDL
# array operation runs through the generic bridge, and the values are the
# reference evaluator's. The fixture's null slices are the ones the kernel
# hands back to the reference (a deopt), which must happen. It also runs
# under kernel verification, with the default tiers and twice in one
# workspace.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
foreach(variable IN ITEMS FSIM_STATIC_KERNEL FSIM_KERNEL_VERIFY FSIM_PROFILE_KERNEL
    FSIM_PROFILE_PHASES FSIM_STATIC_KERNEL_SYNC_LAZY FSIM_STATIC_KERNEL_LAZY_RUNS
    FSIM_KERNEL_IMAGE_REQUIRED FSIM_STATIC_KERNEL_KEEP_ELEMENT_COPIES
    FSIM_STATIC_KERNEL_KEEP_CALL_HELPERS FSIM_KERNEL_WIDE_MASK FSIM_STATIC_KERNEL_TEST_DEOPT
    FSIM_STATIC_KERNEL_TEST_NATIVE_DEOPT)
  unset(ENV{${variable}})
endforeach()
set(compliance "${CMAKE_CURRENT_LIST_DIR}/../../compliance")

function(run_case NAME ENGINE)
  set(source "${compliance}/${TOP_FILE}")
  string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-shaped-native-${TOP}-${NAME}-${workspace_id}")
  fsim_test_workspace("${dir}")
  foreach(setting IN LISTS ARGN)
    string(REGEX MATCH "^([A-Z_0-9]+)=(.*)$" unused "${setting}")
    set(ENV{${CMAKE_MATCH_1}} "${CMAKE_MATCH_2}")
  endforeach()
  set(kinds compile elaborate simulate)
  if(NAME STREQUAL "twice")
    list(APPEND kinds again)
  endif()
  foreach(kind IN LISTS kinds)
    if(kind STREQUAL "compile")
      set(step compile -q --standard 2008 "${source}")
    elseif(kind STREQUAL "elaborate")
      set(step elaborate -q work.${TOP})
    else()
      set(step simulate --engine ${ENGINE})
    endif()
    execute_process(COMMAND "${FSIM_EXECUTABLE}" ${step}
      WORKING_DIRECTORY "${dir}" RESULT_VARIABLE result
      OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
    if(NOT "${result}" STREQUAL "0")
      message(FATAL_ERROR "${NAME}: ${step} failed (${result})\n${stdout}\n${stderr}\nworkspace: ${dir}")
    endif()
    if(NOT kind STREQUAL "compile" AND NOT kind STREQUAL "elaborate"
        AND NOT "${stdout}\n${stderr}" MATCHES "note\\[FSIM-HDL-REPORT\\]: PASS")
      message(FATAL_ERROR "${NAME}: ${kind} did not print PASS\n${stdout}\n${stderr}\nworkspace: ${dir}")
    endif()
  endforeach()
  foreach(setting IN LISTS ARGN)
    string(REGEX MATCH "^([A-Z_0-9]+)=" unused "${setting}")
    unset(ENV{${CMAKE_MATCH_1}})
  endforeach()
  unset(ENV{FSIM_KERNEL_IMAGE_REQUIRED})
  set(${NAME}_stderr "${stderr}" PARENT_SCOPE)
endfunction()

set(TOP_FILE vhdl2008_shaped.vhd)
set(TOP bf_vhdl_shaped_slice_assign)
run_case(interpreter interpreter)
run_case(kernel v4 FSIM_STATIC_KERNEL_SYNC_LAZY=1 FSIM_STATIC_KERNEL_LAZY_RUNS=0
  FSIM_PROFILE_KERNEL=1)
if(kernel_stderr MATCHES "generic-kind VhdlShaped")
  message(FATAL_ERROR "${TOP} kernel: a VHDL array operation ran through the generic bridge\n${kernel_stderr}")
endif()
if(NOT kernel_stderr MATCHES " deopts=[1-9]")
  message(FATAL_ERROR "${TOP} kernel: no null slice went back to the reference\n${kernel_stderr}")
endif()
run_case(verify v4 FSIM_KERNEL_VERIFY=1 FSIM_STATIC_KERNEL_SYNC_LAZY=1
  FSIM_STATIC_KERNEL_LAZY_RUNS=0)
run_case(default v4)
run_case(twice v4)
