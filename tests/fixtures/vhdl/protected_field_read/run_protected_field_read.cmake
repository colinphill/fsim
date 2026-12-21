# SPDX-License-Identifier: Apache-2.0
#
# One field of one element of a protected object's private array of records
# (closure audit item 1(c)): the kernel reads it straight from the object's
# storage, fusing the element part select with the field extract after it,
# instead of copying the whole record first. The compliance fixture
# bf_vhdl_protected_field_reads (a top of the
# compliance topic file vhdl2008_protected.vhd) checks the values (nvc PASS); this test makes
# sure the fused reads are what runs: with every program compiled before it
# first runs, the kernel reports fused field reads and the values are the
# reference evaluator's. It also runs with the kernel's deopt test hook,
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
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-protected-field-read-${TOP}-${NAME}-${workspace_id}")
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

set(TOP_FILE vhdl2008_protected.vhd)
set(TOP bf_vhdl_protected_field_reads)
run_case(interpreter interpreter)
run_case(kernel v4 FSIM_STATIC_KERNEL_SYNC_LAZY=1 FSIM_STATIC_KERNEL_LAZY_RUNS=0
  FSIM_PROFILE_KERNEL=1)
if(NOT kernel_stderr MATCHES "fused_field_reads=[1-9]")
  message(FATAL_ERROR "${TOP} kernel: no field read was fused\n${kernel_stderr}")
endif()
run_case(deopt v4 FSIM_STATIC_KERNEL_TEST_DEOPT=1 FSIM_PROFILE_KERNEL=1)
if(NOT deopt_stderr MATCHES "deopts=[1-9]")
  message(FATAL_ERROR "${TOP} deopt: the test hook deoptimized nothing\n${deopt_stderr}")
endif()
run_case(verify v4 FSIM_KERNEL_VERIFY=1 FSIM_STATIC_KERNEL_SYNC_LAZY=1
  FSIM_STATIC_KERNEL_LAZY_RUNS=0)
run_case(default v4)
run_case(twice v4)
