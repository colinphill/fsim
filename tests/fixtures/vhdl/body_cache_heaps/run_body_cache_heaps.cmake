# SPDX-License-Identifier: Apache-2.0
#
# The persisted lowered-body cache relocates the HIR type ids a program's
# record names (audit r19 F1): a package procedure allocating in two package
# access types (q3.g) is a program taking its invoker's heaps
# (SubprogramRecord::caller_heaps). A workspace elaborates tq1.vhd, then the
# testbench is edited so the design's type table changes (tq4.vhd: types
# declared in the architecture; tq3.vhd: one more package with an access
# type is used) and elaborated again, replaying the cached body: each run
# reports nvc 1.23.1's line, "s=2236 a=3 b=2", on both engines.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
foreach(variable IN ITEMS FSIM_STATIC_KERNEL FSIM_KERNEL_VERIFY FSIM_PROFILE_KERNEL
    FSIM_PROFILE_PHASES)
  unset(ENV{${variable}})
endforeach()
set(fixtures "${CMAKE_CURRENT_LIST_DIR}")
set(expected "s=2236 a=3 b=2")

function(step DIR NAME)
  execute_process(COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${DIR}" RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "${NAME}: ${ARGN} failed (${result})\n${stdout}\n${stderr}\nworkspace: ${DIR}")
  endif()
  set(step_output "${stdout}\n${stderr}" PARENT_SCOPE)
endfunction()

function(check_runs DIR NAME)
  foreach(engine IN ITEMS v4 interpreter)
    step("${DIR}" "${NAME} ${engine}" simulate --engine ${engine})
    if(NOT step_output MATCHES "note\\[FSIM-HDL-REPORT\\]: ${expected}")
      message(FATAL_ERROR "${NAME} ${engine}: expected '${expected}'\n${step_output}\nworkspace: ${DIR}")
    endif()
  endforeach()
endfunction()

foreach(edited IN ITEMS tq4 tq3)
  string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-body-cache-heaps-${edited}-${workspace_id}")
  fsim_test_workspace("${dir}")
  step("${dir}" compile compile -q --standard 2008 "${fixtures}/q0.vhd" "${fixtures}/q1.vhd"
    "${fixtures}/q2.vhd" "${fixtures}/q3.vhd" "${fixtures}/tq1.vhd")
  step("${dir}" "elaborate tq1" elaborate -q work.tq)
  check_runs("${dir}" tq1)
  step("${dir}" "compile ${edited}" compile -q --standard 2008 "${fixtures}/${edited}.vhd")
  step("${dir}" "elaborate ${edited}" elaborate -q work.tq)
  check_runs("${dir}" ${edited})
endforeach()
