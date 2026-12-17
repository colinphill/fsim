# SPDX-License-Identifier: Apache-2.0
#
# A protected object's heap that a program binds per activation (here a
# package procedure with a signal parameter, which runs as one program for
# both objects) is held by the kernel as a shared value, not as kernel
# dynamic storage that each call would read in and write back whole (owner
# Q-R19-1, 12-17: UVVM uart's VVC queues, 1.81 -> 3.14 s). Checked: nvc
# 1.23.1's line on both engines and with program heaps off; with the
# default settings the kernel reports both heaps shared, and a second run
# restoring the kernel's image (which shares them again, build_references)
# prints the line too.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
foreach(variable IN ITEMS FSIM_STATIC_KERNEL FSIM_KERNEL_VERIFY FSIM_PROFILE_KERNEL
    FSIM_PROFILE_PHASES FSIM_STATIC_KERNEL_PROGRAM_HEAPS FSIM_KERNEL_IMAGE_REQUIRED)
  unset(ENV{${variable}})
endforeach()
set(expected "c1=3000 t1=4503000 c2=3000 t2=9004500")

function(run_case NAME ENGINE)
  string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-heap-shared-${NAME}-${workspace_id}")
  fsim_test_workspace("${dir}")
  foreach(setting IN LISTS ARGN)
    string(REGEX MATCH "^([A-Z_0-9]+)=(.*)$" unused "${setting}")
    set(ENV{${CMAKE_MATCH_1}} "${CMAKE_MATCH_2}")
  endforeach()
  set(kinds compile elaborate simulate)
  if(NAME STREQUAL "restored")
    # The first run records the kernel image; the second must restore it.
    list(APPEND kinds again)
  endif()
  foreach(kind IN LISTS kinds)
    if(kind STREQUAL "compile")
      set(step compile -q --standard 2008 "${CMAKE_CURRENT_LIST_DIR}/heap_shared.vhd")
    elseif(kind STREQUAL "elaborate")
      set(step elaborate -q work.heap_shared)
    else()
      set(step simulate --engine ${ENGINE})
    endif()
    if(kind STREQUAL "again")
      set(ENV{FSIM_KERNEL_IMAGE_REQUIRED} 1)
    endif()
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
  unset(ENV{FSIM_KERNEL_IMAGE_REQUIRED})
  if(NOT "${stdout}\n${stderr}" MATCHES "note\\[FSIM-HDL-REPORT\\]: ${expected}")
    message(FATAL_ERROR "${NAME}: expected '${expected}'\n${stdout}\n${stderr}\nworkspace: ${dir}")
  endif()
  set(${NAME}_stderr "${stderr}" PARENT_SCOPE)
endfunction()

run_case(interpreter interpreter)
run_case(off v4 FSIM_STATIC_KERNEL_PROGRAM_HEAPS=0)
run_case(kernel v4 FSIM_PROFILE_KERNEL=1)
if(NOT kernel_stderr MATCHES "count 2 program heap shared \\(bound per activation\\)")
  message(FATAL_ERROR "kernel: the two heaps bound per activation are not shared values\n${kernel_stderr}")
endif()
# (No FSIM_PROFILE_KERNEL: profiling keeps the kernel from recording an
# image.)
run_case(restored v4)
