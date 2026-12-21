# SPDX-License-Identifier: Apache-2.0
#
# A protected object's private array of records with std_logic fields
# (closure audit item 1(c)): its methods read one field in place, place a
# whole record in place, and pass records to and from native program calls.
# The compliance fixture bf_vhdl_protected_nine_valued_elements (a top of the
# compliance topic file vhdl2008_protected.vhd) checks the
# values (nvc and xsim PASS); this test makes sure the kernel's native code
# is what runs them: with every program compiled before it first runs
# (FSIM_STATIC_KERNEL_SYNC_LAZY with FSIM_STATIC_KERNEL_LAZY_RUNS=0), the kernel reports
# in-place parts and direct program calls, and the values are the
# reference evaluator's. A second run in the same workspace repeats it
# (these designs record no kernel image yet: the protected objects' host
# member invokes programs, record_image's whole_operations_host). The
# narrow fixture bf_vhdl_protected_narrow_nine_valued (records of 64 bits or
# less, audit r23 F1) runs the same cases. Each also runs with the kernel's
# deopt test hook (every elided write-back hands the step to the reference
# evaluator, which writes nine-valued elements: audit r23 F3) and under
# kernel verification.
# bf_vhdl_composite_by_reference (wide in/inout formals the native code
# passes by reference, closure audit item 1(a)) runs natively, under kernel
# verification, with the default tiers and twice.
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
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-protected-in-place-${TOP}-${NAME}-${workspace_id}")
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
foreach(TOP IN ITEMS bf_vhdl_protected_nine_valued_elements bf_vhdl_protected_narrow_nine_valued)
  run_case(interpreter interpreter)
  run_case(kernel v4 FSIM_STATIC_KERNEL_SYNC_LAZY=1 FSIM_STATIC_KERNEL_LAZY_RUNS=0
    FSIM_PROFILE_KERNEL=1)
  if(NOT kernel_stderr MATCHES "in_place_parts=[1-9]")
    message(FATAL_ERROR "${TOP} kernel: no element part ran in place\n${kernel_stderr}")
  endif()
  if(NOT kernel_stderr MATCHES "program_calls_direct=[1-9]")
    message(FATAL_ERROR "${TOP} kernel: no program call ran natively\n${kernel_stderr}")
  endif()
  run_case(deopt v4 FSIM_STATIC_KERNEL_TEST_DEOPT=1 FSIM_PROFILE_KERNEL=1)
  if(NOT deopt_stderr MATCHES "deopts=[1-9]")
    message(FATAL_ERROR "${TOP} deopt: the test hook deoptimized nothing\n${deopt_stderr}")
  endif()
  run_case(verify v4 FSIM_KERNEL_VERIFY=1 FSIM_STATIC_KERNEL_SYNC_LAZY=1
    FSIM_STATIC_KERNEL_LAZY_RUNS=0)
  run_case(twice v4)
endforeach()

set(TOP_FILE vhdl2008_concatenation.vhd)
set(TOP bf_vhdl_composite_by_reference)
run_case(interpreter interpreter)
run_case(kernel v4 FSIM_STATIC_KERNEL_SYNC_LAZY=1 FSIM_STATIC_KERNEL_LAZY_RUNS=0
  FSIM_PROFILE_KERNEL=1)
if(NOT kernel_stderr MATCHES "program_calls_direct=[1-9]")
  message(FATAL_ERROR "${TOP} kernel: no program call ran natively\n${kernel_stderr}")
endif()
run_case(verify v4 FSIM_KERNEL_VERIFY=1 FSIM_STATIC_KERNEL_SYNC_LAZY=1
  FSIM_STATIC_KERNEL_LAZY_RUNS=0)
# Every native activation with aliased formals leaves through the failure
# exit before its first operation (FSIM_STATIC_KERNEL_TEST_NATIVE_DEOPT):
# the bytecode that continues reads the formals' own storage, which only
# materialization fills (KF-1217-18).
run_case(native_deopt v4 FSIM_STATIC_KERNEL_TEST_NATIVE_DEOPT=1
  FSIM_STATIC_KERNEL_SYNC_LAZY=1 FSIM_STATIC_KERNEL_LAZY_RUNS=0 FSIM_PROFILE_KERNEL=1)
if(NOT native_deopt_stderr MATCHES "program_calls_finished=[1-9]")
  message(FATAL_ERROR "${TOP} native_deopt: no native call ended through the finish path\n${native_deopt_stderr}")
endif()
run_case(default v4)
run_case(twice v4)

# Unconstrained array formals of more than 64 integers / records, which a
# program copy for the actuals' shape holds as a packed register read by
# element (closure audit item 1(b)).
set(TOP_FILE vhdl2008_unconstrained.vhd)
set(TOP bf_vhdl_unconstrained_wide_element_reads)
run_case(interpreter interpreter)
run_case(kernel v4 FSIM_STATIC_KERNEL_SYNC_LAZY=1 FSIM_STATIC_KERNEL_LAZY_RUNS=0
  FSIM_PROFILE_KERNEL=1)
if(NOT kernel_stderr MATCHES "shaped formals")
  message(FATAL_ERROR "${TOP} kernel: no formal became a packed register\n${kernel_stderr}")
endif()
run_case(verify v4 FSIM_KERNEL_VERIFY=1 FSIM_STATIC_KERNEL_SYNC_LAZY=1
  FSIM_STATIC_KERNEL_LAZY_RUNS=0)
run_case(twice v4)

# One function, two unconstrained formals, sites whose actuals differ in
# shape: program copies that hold one formal packed and the other packed or
# as a container must each run their own operations, natively, after a
# deoptimization and on the operation tier (audit r25 F1).
set(TOP_FILE vhdl2008_nested.vhd)
set(TOP bf_vhdl_mixed_shaped_program_copies)
run_case(interpreter interpreter)
run_case(kernel v4 FSIM_STATIC_KERNEL_SYNC_LAZY=1 FSIM_STATIC_KERNEL_LAZY_RUNS=0
  FSIM_PROFILE_KERNEL=1)
if(NOT kernel_stderr MATCHES "program_calls_direct=[1-9]")
  message(FATAL_ERROR "${TOP} kernel: no program call ran natively\n${kernel_stderr}")
endif()
# Its callee keeps its full-code form (FSIM_STATIC_KERNEL_TWO_STATE=0): a
# direct call of a two-state callee needs the callee's registers known,
# which every deoptimization this hook forces clears, so no call would be
# direct and none would end through the finish path (owner Q-ITEM2-1).
run_case(native_deopt v4 FSIM_STATIC_KERNEL_TEST_NATIVE_DEOPT=1
  FSIM_STATIC_KERNEL_SYNC_LAZY=1 FSIM_STATIC_KERNEL_LAZY_RUNS=0 FSIM_PROFILE_KERNEL=1
  FSIM_STATIC_KERNEL_TWO_STATE=0)
if(NOT native_deopt_stderr MATCHES "program_calls_finished=[1-9]")
  message(FATAL_ERROR "${TOP} native_deopt: no native call ended through the finish path\n${native_deopt_stderr}")
endif()
run_case(verify v4 FSIM_KERNEL_VERIFY=1 FSIM_STATIC_KERNEL_SYNC_LAZY=1
  FSIM_STATIC_KERNEL_LAZY_RUNS=0)
run_case(twice v4)
