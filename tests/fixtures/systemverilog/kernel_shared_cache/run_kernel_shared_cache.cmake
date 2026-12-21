# SPDX-License-Identifier: Apache-2.0
#
# Two designs with concurrent assertions in one workspace share its kernel
# code cache (SK-CACHED-OBJECT-FOREIGN-AUTOMATA, 2026-12-20). A template of
# the second design is the same as one of the first, so the second design's
# first run restores it from the object the first design stored. That object
# also holds the first design's templates, which call the first design's
# attempt automata. They are loaded from the cache before the object is
# linked. Before, the link failed ("JIT session error: Symbols not found")
# and the template was compiled again. Both designs are tops of the
# compliance topic file sv_units_4.sv, which checks their values; this test
# checks the restored code is what runs. Every program is compiled before it
# first runs (synchronous lazy tiers), under kernel verification.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
foreach(variable IN ITEMS FSIM_STATIC_KERNEL FSIM_KERNEL_VERIFY FSIM_PROFILE_KERNEL
    FSIM_PROFILE_PHASES FSIM_STATIC_KERNEL_SYNC_LAZY FSIM_STATIC_KERNEL_LAZY_RUNS
    FSIM_STATIC_KERNEL_VERIFY FSIM_KERNEL_IMAGE_REQUIRED FSIM_KERNEL_SVA_NATIVE
    FSIM_KERNEL_SVA_CHECK)
  unset(ENV{${variable}})
endforeach()
set(ENV{FSIM_STATIC_KERNEL_SYNC_LAZY} 1)
set(ENV{FSIM_STATIC_KERNEL_LAZY_RUNS} 0)
set(ENV{FSIM_STATIC_KERNEL_VERIFY} 1)

set(source "${CMAKE_CURRENT_LIST_DIR}/../../compliance/sv_units_4.sv")
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(dir "${CMAKE_CURRENT_BINARY_DIR}/fsim-kernel-shared-cache-${workspace_id}")
fsim_test_workspace("${dir}")

function(step NAME)
  execute_process(COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${dir}" RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
  set(output "${stdout}\n${stderr}")
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "${NAME}: failed (${result})\n${output}\nworkspace: ${dir}")
  endif()
  if(output MATCHES "JIT session error")
    message(FATAL_ERROR "${NAME}: a stored object did not link\n${output}\nworkspace: ${dir}")
  endif()
  set(output "${output}" PARENT_SCOPE)
endfunction()

step(compile compile -q --standard 2017 "${source}")
step(first-elaborate elaborate -q --no-aot --top sv_sva_clock_declaration_forms)
step(first-simulate simulate --engine v4)
if(NOT output MATCHES "PASS")
  message(FATAL_ERROR "first design: no PASS\n${output}\nworkspace: ${dir}")
endif()
step(second-elaborate elaborate -q --no-aot --top sv_sva_sampled_class_property)
set(ENV{FSIM_PROFILE_PHASES} 1)
step(second-simulate simulate --engine v4)
unset(ENV{FSIM_PROFILE_PHASES})
if(NOT output MATCHES "PASS")
  message(FATAL_ERROR "second design: no PASS\n${output}\nworkspace: ${dir}")
endif()
# The second design's first run restores code the first design stored.
string(REGEX MATCHALL "static-kernel-codegen restored=[0-9]+" restored_lines "${output}")
set(restored 0)
foreach(line IN LISTS restored_lines)
  string(REGEX REPLACE ".*restored=" "" count "${line}")
  if(count GREATER restored)
    set(restored ${count})
  endif()
endforeach()
if(restored EQUAL 0)
  message(FATAL_ERROR "second design: no template restored from the shared cache\n${output}\nworkspace: ${dir}")
endif()
# Its second run links the code from the warm manifest, which lists the
# automata every listed object calls, the first design's included.
set(ENV{FSIM_PROFILE_PHASES} 1)
step(second-again simulate --engine v4)
unset(ENV{FSIM_PROFILE_PHASES})
if(NOT output MATCHES "PASS")
  message(FATAL_ERROR "second design, second run: no PASS\n${output}\nworkspace: ${dir}")
endif()
if(output MATCHES "warm-link-refused" OR NOT output MATCHES "linked-without-generator=[1-9]")
  message(FATAL_ERROR "second design, second run: not linked from the warm manifest\n${output}\nworkspace: ${dir}")
endif()
message(STATUS "second design restored ${restored} templates from the shared cache")
