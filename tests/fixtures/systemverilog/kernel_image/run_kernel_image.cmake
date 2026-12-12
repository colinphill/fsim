# SPDX-License-Identifier: Apache-2.0
#
# Persisted static-kernel images. Each case is simulated on the v4 engine
# three ways from one workspace: elaborated without ahead-of-time state (the
# reference transcript), then with `--aot`, which records the kernel image,
# and simulated with FSIM_KERNEL_IMAGE_REQUIRED=1, so the kernel must
# restore that image; and under FSIM_VERIFY_ARTIFACT=1, where the kernel is
# built afresh and its image must equal the stored one (FSIM-ART-0014
# otherwise). Every transcript must equal the reference. The restored run
# must also take every kernel template's native code from the image
# (`static-kernel-codegen restored=N of=N` under FSIM_PROFILE_PHASES): a
# body field that is part of a template's code key but not of the image
# makes the restored keys differ, and the run compiles everything again.
# Restored code is linked without the code generator (Q-C2-7: the warm
# manifest, `static-kernel-codegen linked-without-generator=N`), both after
# `--aot` and in the run after a normal run (simulate_warm), whose code the
# normal run compiled.

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE_DIR OR NOT IS_DIRECTORY "${FSIM_FIXTURE_DIR}")
  message(FATAL_ERROR "FSIM_FIXTURE_DIR must name the kernel image fixture directory")
endif()
if(NOT DEFINED FSIM_SCHEDULING_FIXTURE_DIR
    OR NOT IS_DIRECTORY "${FSIM_SCHEDULING_FIXTURE_DIR}")
  message(FATAL_ERROR
    "FSIM_SCHEDULING_FIXTURE_DIR must name the scheduling fixture directory")
endif()
foreach(variable IN ITEMS FSIM_KERNEL_IMAGE_REQUIRED FSIM_VERIFY_ARTIFACT
    FSIM_STATIC_KERNEL_PLAN_CACHE)
  unset(ENV{${variable}})
endforeach()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace "${CMAKE_CURRENT_BINARY_DIR}/fsim-kernel-image-${workspace_id}")
file(MAKE_DIRECTORY "${workspace}")

function(run_fsim_step CASE_NAME STEP_NAME)
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${case_dir}"
    RESULT_VARIABLE result
    OUTPUT_FILE "${case_dir}/${STEP_NAME}.stdout"
    ERROR_FILE "${case_dir}/${STEP_NAME}.stderr")
  if(NOT "${result}" STREQUAL "0")
    file(READ "${case_dir}/${STEP_NAME}.stdout" stdout)
    file(READ "${case_dir}/${STEP_NAME}.stderr" stderr)
    message(FATAL_ERROR
      "${CASE_NAME} ${STEP_NAME} failed (${result})\n"
      "stdout:\n${stdout}\nstderr:\n${stderr}\n"
      "workspace: ${case_dir}")
  endif()
endfunction()

function(read_transcript STEP_NAME OUTPUT)
  file(READ "${case_dir}/${STEP_NAME}.stdout" text)
  string(REPLACE "\r\n" "\n" text "${text}")
  # The phase profile (FSIM_PROFILE_PHASES) prints one timing line.
  string(REGEX REPLACE "FSIM-PROFILE [^\n]*\n" "" text "${text}")
  set(${OUTPUT} "${text}" PARENT_SCOPE)
endfunction()

# kernel_image_programs: shared VHDL programs and their specialized copies
# recorded by --aot (F-BF-P1B0-AOT-WRONG): a copy whose body is restored
# from the recorded bodies must take the reads compile_once notes
# (note_program_copy_reads). With that call disabled (probe build 12-10)
# the FSIM_VERIFY_ARTIFACT run fails with FSIM-ART-0014 (the image differs).
set(cases
  kernel_image_lanes
  kernel_image_vhdl
  kernel_image_programs
  mixed_domain_boundary
  a2_native_chain
  a2_chain_fork_merge
  fixed_array_write
  ordered_wave_native
  nba_batch_before_active)

foreach(case_name IN LISTS cases)
  set(case_dir "${workspace}/${case_name}")
  file(MAKE_DIRECTORY "${case_dir}")
  set(top "${case_name}")
  if(EXISTS "${FSIM_FIXTURE_DIR}/${case_name}.vhd")
    set(top "${case_name}(tb)")
    file(COPY_FILE "${FSIM_FIXTURE_DIR}/${case_name}.vhd"
      "${case_dir}/${case_name}.vhd")
    run_fsim_step("${case_name}" compile
      compile -q --lang vhdl --standard 2008 "${case_name}.vhd")
  elseif(case_name STREQUAL "mixed_domain_boundary")
    file(COPY_FILE "${FSIM_SCHEDULING_FIXTURE_DIR}/mixed_language_leaf.vhd"
      "${case_dir}/mixed_language_leaf.vhd")
    file(COPY_FILE "${FSIM_SCHEDULING_FIXTURE_DIR}/${case_name}.sv"
      "${case_dir}/${case_name}.sv")
    run_fsim_step("${case_name}" compile_vhdl
      compile -q --standard 2008 mixed_language_leaf.vhd)
    run_fsim_step("${case_name}" compile compile -q "${case_name}.sv")
  elseif(EXISTS "${FSIM_FIXTURE_DIR}/${case_name}.sv")
    file(COPY_FILE "${FSIM_FIXTURE_DIR}/${case_name}.sv"
      "${case_dir}/${case_name}.sv")
    run_fsim_step("${case_name}" compile compile -q "${case_name}.sv")
  else()
    file(COPY_FILE "${FSIM_SCHEDULING_FIXTURE_DIR}/${case_name}.sv"
      "${case_dir}/${case_name}.sv")
    run_fsim_step("${case_name}" compile compile -q "${case_name}.sv")
  endif()

  run_fsim_step("${case_name}" elaborate_reference
    elaborate -q --top "${top}" --no-aot --optimization O2)
  run_fsim_step("${case_name}" simulate_reference simulate --engine v4)
  read_transcript(simulate_reference expected)
  set(ENV{FSIM_PROFILE_PHASES} 1)
  run_fsim_step("${case_name}" simulate_warm simulate --engine v4)
  unset(ENV{FSIM_PROFILE_PHASES})
  file(READ "${case_dir}/simulate_warm.stderr" warm_profile)
  string(REGEX MATCH
    "fsim-profile: static-kernel-codegen restored=([0-9]+) of=([0-9]+)"
    restored "${warm_profile}")
  if(NOT restored)
    message(FATAL_ERROR
      "${case_name} simulate_warm reported no restored code\n"
      "${warm_profile}\nworkspace: ${case_dir}")
  endif()
  if(FSIM_WARM_LINK AND NOT CMAKE_MATCH_1 EQUAL 0
      AND NOT warm_profile MATCHES "static-kernel-codegen linked-without-generator=")
    message(FATAL_ERROR
      "${case_name} simulate_warm restored code through the code generator\n"
      "${warm_profile}\nworkspace: ${case_dir}")
  endif()

  run_fsim_step("${case_name}" elaborate_aot
    elaborate -q --top "${top}" --aot --aot-scope kernel --optimization O2)
  set(ENV{FSIM_KERNEL_IMAGE_REQUIRED} 1)
  set(ENV{FSIM_PROFILE_PHASES} 1)
  run_fsim_step("${case_name}" simulate_restored simulate --engine v4)
  unset(ENV{FSIM_PROFILE_PHASES})
  unset(ENV{FSIM_KERNEL_IMAGE_REQUIRED})
  file(READ "${case_dir}/simulate_restored.stderr" restored_profile)
  string(REGEX MATCH
    "fsim-profile: static-kernel-codegen restored=([0-9]+) of=([0-9]+)"
    restored "${restored_profile}")
  if(NOT restored OR NOT CMAKE_MATCH_1 EQUAL CMAKE_MATCH_2)
    message(FATAL_ERROR
      "${case_name} simulate_restored did not restore every kernel template\n"
      "${restored_profile}\nworkspace: ${case_dir}")
  endif()
  if(FSIM_WARM_LINK AND NOT restored_profile MATCHES
      "static-kernel-codegen linked-without-generator=${CMAKE_MATCH_1} ")
    message(FATAL_ERROR
      "${case_name} simulate_restored did not link its code without the code generator\n"
      "${restored_profile}\nworkspace: ${case_dir}")
  endif()
  set(ENV{FSIM_VERIFY_ARTIFACT} 1)
  run_fsim_step("${case_name}" simulate_verified simulate --engine v4)
  unset(ENV{FSIM_VERIFY_ARTIFACT})

  foreach(step IN ITEMS simulate_warm simulate_restored simulate_verified)
    read_transcript(${step} actual)
    if(NOT actual STREQUAL expected)
      message(FATAL_ERROR
        "${case_name} ${step} transcript differs from the reference\n"
        "Expected:\n${expected}Actual:\n${actual}\n"
        "workspace: ${case_dir}")
    endif()
  endforeach()
  message(STATUS "Kernel image witness passed: ${case_name}")
endforeach()

if(NOT "$ENV{KEEP_WORKSPACE}" STREQUAL "1")
  file(REMOVE_RECURSE "${workspace}")
endif()
