# SPDX-License-Identifier: Apache-2.0
#
# Runs one self-checking language-compliance fixture through the fsim CLI.
# The fixture's first lines carry its options:
#
#   // fsim: top=<top> [std=<standard>] [lang=<language>]
#   -- fsim: top=<entity(architecture)> [std=2008] [compat=<profile>]
#
# optimization=<level> elaborates at that level (--optimization O0..O3);
# the default is the configuration's.
#
# Each bind=<instance>=<target> option becomes a project binding of the
# workspace configuration script, `fsim::bind add <instance> -target
# <target>` in the workspace's fsim.tcl, written before the first compile:
# compile gives the bindings to analysis and records their digest, and
# elaborate applies the same bindings (FSIM-WS-004 when they differ).
#
# A fixture passes when every step succeeds, simulation prints a line that is
# exactly PASS (or a VHDL report whose text is PASS), and no error, failure,
# or fatal report is emitted other than the expected ones.
#
# A fixture that checks a report a package body itself issues (a severity
# error report of IEEE.FIXED_GENERIC_PKG on a division by zero, say) lists
# each such report line exactly, one per line, in <fixture name>.expected-errors
# beside it (lines starting with '#' are comments). The check counts: each
# listed line stands for one printed report, so a report printed N times is
# listed N times. A listed line not printed fails the fixture, and so does a
# report printed more often than it is listed or any other error, failure or
# fatal report (F-K-V176).
#
# nowarn: the simulation prints no warning either (a fixture checking that
# an engine-internal operation issues no diagnostic of its own).
#
# Several tops (top=a top=b ...): a topic file holding several self-checking
# designs (owner decision 2026-12-20, test corpus consolidation). The file is
# compiled once; each top is then elaborated and simulated in turn, in the
# order listed, and must pass the checks above on its own (PASS, no error,
# failure or fatal report; on gate lanes the same output on a second run).
# Every top runs even after one fails; the test then fails naming each
# failing top. Such a file takes no with=, bind= or generic=; its before=
# file (compiled first, once) holds the prerequisites of all its tops. Its
# expected-errors companion, if any, lists each top's expected reports after a
# line [top=<top as in the header>]; each top's reports are accounted for as a
# single design's are. FSIM_COMPLIANCE_OUTPUT_DIR (environment), when
# set, receives each top's elaborate and simulate output as
# <fixture>.<index>.out, for comparing a topic file with the tests it holds.

# (IN_LIST below.)
cmake_policy(SET CMP0057 NEW)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/FsimTestWorkspace.cmake")

# FSIM_TEST_ENVIRONMENT: NAME=VALUE settings (a list) for this test's fsim
# runs, given on the command line so that variants of one fixture (the
# bytecode tier, generated code from the first activation) are distinct
# commands.
foreach(setting IN LISTS FSIM_TEST_ENVIRONMENT)
  if(NOT setting MATCHES "^([A-Za-z_][A-Za-z0-9_]*)=(.*)$")
    message(FATAL_ERROR "FSIM_TEST_ENVIRONMENT entry is not NAME=VALUE: ${setting}")
  endif()
  set(ENV{${CMAKE_MATCH_1}} "${CMAKE_MATCH_2}")
endforeach()

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE OR NOT EXISTS "${FSIM_FIXTURE}")
  message(FATAL_ERROR "FSIM_FIXTURE must name a compliance fixture")
endif()
if(NOT DEFINED FSIM_ENGINE)
  set(FSIM_ENGINE interpreter)
endif()

file(STRINGS "${FSIM_FIXTURE}" header LIMIT_COUNT 3)
set(tops "")
set(standard "")
set(language "")
set(compatibility "")
set(before "")
set(with "")
set(generics "")
set(bindings "")
set(optimization "")
set(no_warnings OFF)
foreach(line IN LISTS header)
  if(line MATCHES "fsim:(.*)$")
    string(STRIP "${CMAKE_MATCH_1}" options)
    string(REPLACE " " ";" options "${options}")
    foreach(option IN LISTS options)
      if(option MATCHES "^top=(.+)$")
        list(APPEND tops "${CMAKE_MATCH_1}")
      elseif(option MATCHES "^std=(.+)$")
        set(standard "${CMAKE_MATCH_1}")
      elseif(option MATCHES "^lang=(.+)$")
        set(language "${CMAKE_MATCH_1}")
      elseif(option MATCHES "^compat=(.+)$")
        # A VHDL compatibility option (--vhdl-compatibility).
        set(compatibility "${CMAKE_MATCH_1}")
      elseif(option MATCHES "^optimization=(O[0-3])$")
        # The optimization level elaborate builds at (--optimization).
        set(optimization --optimization "${CMAKE_MATCH_1}")
      elseif(option STREQUAL "nowarn")
        set(no_warnings ON)
      elseif(option MATCHES "^generic=(.+)$")
        # A top-level generic override passed to elaborate as --generic.
        list(APPEND generics --generic "${CMAKE_MATCH_1}")
      elseif(option MATCHES "^bind=([^=]+)=(.+)$")
        # A project binding (fsim::bind) retargeting one instance path.
        string(APPEND bindings
          "fsim::bind add ${CMAKE_MATCH_1} -target ${CMAKE_MATCH_2}\n")
      elseif(option MATCHES "^with=(.+)$")
        # A source compiled into the same library in the same invocation,
        # ahead of the fixture (its units are analyzed in this compile).
        set(with "${CMAKE_MATCH_1}")
      elseif(option MATCHES "^before=(.+)$")
        # A source compiled into the same library first, for example to
        # exercise re-analysis of a unit it defines.
        set(before "${CMAKE_MATCH_1}")
      endif()
    endforeach()
  endif()
endforeach()
list(LENGTH tops top_count)
if(top_count EQUAL 0)
  message(FATAL_ERROR "${FSIM_FIXTURE} has no 'fsim: top=' header")
endif()
list(GET tops 0 top)
get_filename_component(fixture_stem_check "${FSIM_FIXTURE}" NAME_WE)
get_filename_component(fixture_directory_check "${FSIM_FIXTURE}" DIRECTORY)
# A file of several top units holds one section (`-- ==== <stem> ====`) per
# unit, and each section declares exactly one of the header's top units (as an
# entity, configuration, module, program, interface or config; comments and the
# interface type of a virtual interface do not count): a section without its top
# would be compiled and never run. A top is the unit and its architecture
# (`e(a1)`), named once; architectures of one entity are tops of the one
# section that declares the entity (owner decision 2026-12-21). A file of one
# top unit has no section lines.
set(section_tops "")
set(top_identities "")
foreach(section_top IN LISTS tops)
  # The top without a library (`work.`); VHDL names in lower case.
  string(REGEX REPLACE "^[A-Za-z_][A-Za-z0-9_]*\\.(.+)$" "\\1" section_top "${section_top}")
  string(REPLACE "\\" "/" section_top "${section_top}")
  if(NOT FSIM_FIXTURE MATCHES "\\.sv$|\\.v$")
    string(TOLOWER "${section_top}" section_top)
  endif()
  if(section_top IN_LIST top_identities)
    message(FATAL_ERROR "${FSIM_FIXTURE}: top '${section_top}' is named twice")
  endif()
  list(APPEND top_identities "${section_top}")
  # The design unit's name: without the architecture.
  string(REGEX REPLACE "\\([^()]*\\)$" "" section_top "${section_top}")
  if(NOT section_top IN_LIST section_tops)
    list(APPEND section_tops "${section_top}")
  endif()
endforeach()
list(LENGTH section_tops top_unit_count)
file(READ "${FSIM_FIXTURE}" section_text)
# List-safe lines: `;`, `[`, `]` and `\` would join or split list elements
# (an extended identifier's backslashes become `/`, in the tops too).
string(REPLACE ";" "," section_text "${section_text}")
string(REPLACE "[" "(" section_text "${section_text}")
string(REPLACE "]" ")" section_text "${section_text}")
string(REPLACE "\\" "/" section_text "${section_text}")
string(REPLACE "\n" ";" section_lines "${section_text}")
set(section_count 0)
foreach(section_line IN LISTS section_lines)
  if(section_line MATCHES "^(--|//) ==== [A-Za-z0-9_$]+ ====$")
    math(EXPR section_count "${section_count} + 1")
    set(section_units_${section_count} "")
    continue()
  endif()
  if(section_count EQUAL 0)
    continue()
  endif()
  if(NOT FSIM_FIXTURE MATCHES "\\.sv$|\\.v$")
    string(TOLOWER "${section_line}" section_line)
    string(REGEX REPLACE "--.*$" "" section_line "${section_line}")
  else()
    string(REGEX REPLACE "//.*$" "" section_line "${section_line}")
    string(REGEX REPLACE "virtual[ \t]+interface" "virtual" section_line "${section_line}")
  endif()
  # Every unit a line declares (`;` reads as `,` here).
  string(REGEX MATCHALL "(^|[ \t,])(entity|configuration|config|module|macromodule|program|interface)[ \t]+(automatic[ \t]+|static[ \t]+)?(/[^ \t,]+|[A-Za-z_][A-Za-z0-9_$]*)"
    section_declarations "${section_line}")
  foreach(section_declaration IN LISTS section_declarations)
    string(REGEX REPLACE "^.*[ \t]" "" section_declaration "${section_declaration}")
    list(APPEND section_units_${section_count} "${section_declaration}")
  endforeach()
endforeach()
if(top_unit_count EQUAL 1 AND section_count GREATER 0)
  message(FATAL_ERROR
    "${FSIM_FIXTURE}: ${section_count} sections for one top; a file of one top has no sections")
endif()
if(top_unit_count GREATER 1)
  if(NOT section_count EQUAL top_unit_count)
    message(FATAL_ERROR
      "${FSIM_FIXTURE}: ${section_count} sections for ${top_unit_count} tops")
  endif()
  foreach(section_top IN LISTS section_tops)
    set(section_homes 0)
    foreach(section_index RANGE 1 ${section_count})
      if(section_top IN_LIST section_units_${section_index})
        math(EXPR section_homes "${section_homes} + 1")
      endif()
    endforeach()
    if(NOT section_homes EQUAL 1)
      message(FATAL_ERROR
        "${FSIM_FIXTURE}: top '${section_top}' is declared in ${section_homes} sections; "
        "each top is declared in one")
    endif()
  endforeach()
  foreach(section_index RANGE 1 ${section_count})
    set(section_found "")
    foreach(section_top IN LISTS section_tops)
      if(section_top IN_LIST section_units_${section_index})
        list(APPEND section_found "${section_top}")
      endif()
    endforeach()
    list(LENGTH section_found section_found_count)
    if(NOT section_found_count EQUAL 1)
      message(FATAL_ERROR
        "${FSIM_FIXTURE}: section ${section_index} declares ${section_found_count} "
        "of the header's tops (${section_found}); each section declares one")
    endif()
  endforeach()
endif()
if(top_count GREATER 1 AND (NOT with STREQUAL ""
   OR NOT bindings STREQUAL "" OR NOT generics STREQUAL ""))
  message(FATAL_ERROR
    "${FSIM_FIXTURE}: a file with several tops takes no with=, "
    "bind= or generic=")
endif()

get_filename_component(fixture_name "${FSIM_FIXTURE}" NAME_WE)
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace
  "${CMAKE_CURRENT_BINARY_DIR}/fsim-compliance-${fixture_name}-${workspace_id}")
fsim_test_workspace("${workspace}")
get_filename_component(fixture_file "${FSIM_FIXTURE}" NAME)
file(COPY_FILE "${FSIM_FIXTURE}" "${workspace}/${fixture_file}")
if(NOT bindings STREQUAL "")
  file(WRITE "${workspace}/fsim.tcl" "${bindings}")
endif()
get_filename_component(fixture_directory "${FSIM_FIXTURE}" DIRECTORY)
if(NOT with STREQUAL "")
  string(REGEX REPLACE "\\.in$" "" with_file "${with}")
  file(COPY_FILE "${fixture_directory}/${with}" "${workspace}/${with_file}")
endif()
if(NOT before STREQUAL "")
  string(REGEX REPLACE "\\.in$" "" before_file "${before}")
  file(COPY_FILE "${fixture_directory}/${before}" "${workspace}/${before_file}")
endif()

set(compile_args compile -q)
if(NOT language STREQUAL "")
  list(APPEND compile_args --lang "${language}")
endif()
if(NOT standard STREQUAL "")
  list(APPEND compile_args --standard "${standard}")
endif()
if(NOT compatibility STREQUAL "")
  list(APPEND compile_args --vhdl-compatibility "${compatibility}")
endif()
if(NOT with STREQUAL "")
  list(APPEND compile_args "${with_file}")
endif()
list(APPEND compile_args "${fixture_file}")

function(run_step step)
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${workspace}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR
      "${fixture_name} ${step} failed (${result}):\n${output}\n"
      "workspace: ${workspace}")
  endif()
  set(step_output "${output}" PARENT_SCOPE)
endfunction()

# Compile and elaborate: the same for every engine.
macro(prepare_design)
  if(NOT before STREQUAL "")
    set(before_args ${compile_args})
    list(REMOVE_AT before_args -1)
    list(APPEND before_args "${before_file}")
    run_step(compile-before ${before_args})
  endif()
  run_step(compile ${compile_args})
  if(top_count EQUAL 1)
    run_step(elaborate elaborate -q --no-aot --top "${top}" ${optimization}
      ${generics})
    # A report an elaboration-time evaluation issues (a signal's initial
    # value, IEEE 1076-2008 14.4.2.5) prints in the elaborate step.
    set(elaborate_output "${step_output}")
  else()
    # Several tops: each is elaborated in turn below.
    set(elaborate_output "")
  endif()
endmacro()

# The engines registered for this fixture (FSIM_ENGINES, comma-separated)
# share one compile and elaboration: the first engine test to run prepares
# the design in a build-tree directory under a lock, keyed by this fsim build
# and the fixture's inputs; each engine copies it into its own workspace and
# simulates there; the last one removes it. A directory an earlier build or
# a filtered run left behind fails the key and is prepared again.
set(engines "")
if(DEFINED FSIM_ENGINES)
  string(REPLACE "," ";" engines "${FSIM_ENGINES}")
endif()
list(LENGTH engines engine_count)
if(engine_count GREATER 1 AND FSIM_ENGINE IN_LIST engines)
  set(prepared "${CMAKE_CURRENT_BINARY_DIR}/fsim-compliance-prepared-${fixture_name}")
  get_filename_component(fsim_directory "${FSIM_EXECUTABLE}" DIRECTORY)
  file(MD5 "${FSIM_EXECUTABLE}" key)
  # The fsim libraries and the precompiled standard libraries (build tree:
  # beside fsim; install: under ../lib and ../share).
  file(GLOB fsim_libraries "${fsim_directory}/*fsim*" "${fsim_directory}/../lib/*fsim*")
  file(GLOB_RECURSE standard_keys
    "${fsim_directory}/share/fsim/lib/*/standard-library.key"
    "${fsim_directory}/../share/fsim/lib/*/standard-library.key")
  list(APPEND fsim_libraries ${standard_keys})
  list(SORT fsim_libraries)
  foreach(library IN LISTS fsim_libraries)
    if(NOT IS_DIRECTORY "${library}")
      file(SIZE "${library}" size)
      file(TIMESTAMP "${library}" stamp "%Y%m%d%H%M%S" UTC)
      string(APPEND key ";${library}:${size}:${stamp}")
    endif()
  endforeach()
  foreach(input IN ITEMS "${FSIM_FIXTURE}" "${CMAKE_CURRENT_LIST_FILE}")
    file(MD5 "${input}" digest)
    string(APPEND key ";${digest}")
  endforeach()
  foreach(input IN ITEMS "${with}" "${before}")
    if(NOT input STREQUAL "")
      file(MD5 "${fixture_directory}/${input}" digest)
      string(APPEND key ";${digest}")
    endif()
  endforeach()
  # Every FSIM_* setting of this run (lanes differ by them: verify, plain,
  # bytecode, P1+b0), audit F1.
  execute_process(COMMAND "${CMAKE_COMMAND}" -E environment
    OUTPUT_VARIABLE environment_text)
  # A value may hold ";": keep it inside its line (audit A1 12-13).
  string(REPLACE ";" "<semicolon>" environment_text "${environment_text}")
  string(REPLACE "\n" ";" environment_lines "${environment_text}")
  list(FILTER environment_lines INCLUDE REGEX "^FSIM_")
  list(SORT environment_lines)
  string(APPEND key ";${environment_lines}")
  string(MD5 key "${key}")
  file(LOCK "${prepared}.lock" GUARD PROCESS TIMEOUT 1200
    RESULT_VARIABLE lock_result)
  if(NOT lock_result STREQUAL "0")
    message(FATAL_ERROR "${fixture_name}: cannot lock ${prepared}.lock: ${lock_result}")
  endif()
  set(marker "${prepared}/.fsim-compliance-prepared")
  set(users "")
  set(reuse OFF)
  if(EXISTS "${marker}")
    file(STRINGS "${marker}" marker_lines)
    list(GET marker_lines 0 marker_key)
    if(marker_key STREQUAL key)
      list(SUBLIST marker_lines 1 -1 users)
      if(NOT FSIM_ENGINE IN_LIST users)
        set(reuse ON)
      endif()
    endif()
  endif()
  if(NOT reuse)
    file(REMOVE_RECURSE "${prepared}")
    file(MAKE_DIRECTORY "${prepared}")
    file(COPY "${workspace}/" DESTINATION "${prepared}")
    set(engine_workspace "${workspace}")
    set(workspace "${prepared}")
    prepare_design()
    set(workspace "${engine_workspace}")
    file(WRITE "${prepared}/.fsim-elaborate-output" "${elaborate_output}")
    set(users "")
  endif()
  list(APPEND users "${FSIM_ENGINE}")
  string(REPLACE ";" "\n" user_lines "${users}")
  file(WRITE "${marker}" "${key}\n${user_lines}\n")
  file(COPY "${prepared}/" DESTINATION "${workspace}")
  file(READ "${workspace}/.fsim-elaborate-output" elaborate_output)
  list(LENGTH users user_count)
  if(user_count GREATER_EQUAL engine_count)
    file(REMOVE_RECURSE "${prepared}")
  endif()
  file(LOCK "${prepared}.lock" RELEASE)
else()
  prepare_design()
endif()
if(top_count GREATER 1)
  # Each top in turn: elaborate, simulate, the single-design checks; every
  # top runs, and the failures are reported together.
  function(run_top_step out_result out_output)
    execute_process(
      COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
      WORKING_DIRECTORY "${workspace}"
      RESULT_VARIABLE result
      OUTPUT_VARIABLE output
      ERROR_VARIABLE output)
    set(${out_result} "${result}" PARENT_SCOPE)
    set(${out_output} "${output}" PARENT_SCOPE)
  endfunction()
  function(rerun_comparable text out)
    string(REGEX REPLACE "(^|\n)(FSIM-PHASE|FSIM-PROFILE|fsim-profile:|fsim-kernel:)[^\n]*" ""
      text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
  endfunction()
  # The companion's [top=...] sections: expected_<index> holds that top's lines.
  set(several_expected_file
    "${fixture_directory_check}/${fixture_stem_check}.expected-errors")
  if(EXISTS "${several_expected_file}")
    file(STRINGS "${several_expected_file}" several_expected_lines)
    set(section "")
    foreach(line IN LISTS several_expected_lines)
      if(line STREQUAL "" OR line MATCHES "^#")
        continue()
      endif()
      if(line MATCHES "^\\[top=(.+)\\]$")
        list(FIND tops "${CMAKE_MATCH_1}" section)
        if(section EQUAL -1)
          message(FATAL_ERROR "${several_expected_file}: [top=${CMAKE_MATCH_1}] "
            "names no top of ${fixture_name}")
        endif()
        math(EXPR section "${section} + 1")
        continue()
      endif()
      if(section STREQUAL "")
        message(FATAL_ERROR "${several_expected_file}: a line before the first "
          "[top=...] section: ${line}")
      endif()
      list(APPEND expected_${section} "${line}")
    endforeach()
  endif()
  set(failures "")
  set(top_index 0)
  foreach(each_top IN LISTS tops)
    math(EXPR top_index "${top_index} + 1")
    set(problem "")
    run_top_step(result elaborated elaborate -q --no-aot --top "${each_top}"
      ${optimization})
    set(simulated "")
    if(NOT result STREQUAL "0")
      set(problem "elaborate failed (${result})")
    else()
      run_top_step(result simulated simulate --engine "${FSIM_ENGINE}")
      # Each listed report accounts for one printed report, from the
      # simulation or else from the elaborate step.
      set(remaining_simulated "${simulated}")
      set(remaining_elaborated "${elaborated}")
      foreach(expected IN LISTS expected_${top_index})
        string(FIND "${remaining_simulated}" "${expected}" expected_at)
        if(NOT expected_at EQUAL -1)
          string(LENGTH "${expected}" expected_length)
          math(EXPR expected_end "${expected_at} + ${expected_length}")
          string(SUBSTRING "${remaining_simulated}" 0 ${expected_at} expected_before)
          string(SUBSTRING "${remaining_simulated}" ${expected_end} -1 expected_after)
          set(remaining_simulated "${expected_before}${expected_after}")
          continue()
        endif()
        string(FIND "${remaining_elaborated}" "${expected}" expected_at)
        if(NOT expected_at EQUAL -1)
          string(LENGTH "${expected}" expected_length)
          math(EXPR expected_end "${expected_at} + ${expected_length}")
          string(SUBSTRING "${remaining_elaborated}" 0 ${expected_at} expected_before)
          string(SUBSTRING "${remaining_elaborated}" ${expected_end} -1 expected_after)
          set(remaining_elaborated "${expected_before}${expected_after}")
          continue()
        endif()
        string(CONCAT problem "did not print the expected report (or printed "
          "it fewer times than listed): ${expected}")
        break()
      endforeach()
      if(NOT problem STREQUAL "")
        # reported below
      elseif(NOT result STREQUAL "0")
        set(problem "simulate failed (${result})")
      elseif("${remaining_elaborated}${remaining_simulated}" MATCHES "(error|failure|fatal)\\[")
        set(problem "reported an error")
      elseif(no_warnings AND simulated MATCHES "warning\\[")
        set(problem "printed a warning")
      elseif(NOT simulated MATCHES "(^|\n|: )PASS(\r?\n|$)")
        set(problem "did not print PASS")
      elseif(DEFINED ENV{FSIM_TEST_RERUN} AND NOT "$ENV{FSIM_TEST_RERUN}" STREQUAL "0")
        run_top_step(result again simulate --engine "${FSIM_ENGINE}")
        rerun_comparable("${simulated}" first_comparable)
        rerun_comparable("${again}" again_comparable)
        if(NOT result STREQUAL "0" OR NOT first_comparable STREQUAL again_comparable)
          set(problem "the second run printed something else:\n${again}")
        endif()
      endif()
    endif()
    if(DEFINED ENV{FSIM_COMPLIANCE_OUTPUT_DIR})
      file(WRITE "$ENV{FSIM_COMPLIANCE_OUTPUT_DIR}/${fixture_name}.${top_index}.out"
        "top=${each_top}\n--- elaborate\n${elaborated}--- simulate\n${simulated}")
    endif()
    if(NOT problem STREQUAL "")
      string(APPEND failures
        "\n== top ${top_index} ${each_top}: ${problem}\n${elaborated}${simulated}")
    endif()
  endforeach()
  if(NOT failures STREQUAL "")
    message(FATAL_ERROR
      "${fixture_name}: tops failed:${failures}\nworkspace: ${workspace}")
  endif()
  fsim_test_workspace_cleanup()
  return()
endif()

run_step(simulate simulate --engine "${FSIM_ENGINE}")
set(unexpected_output "${step_output}")
get_filename_component(fixture_directory "${FSIM_FIXTURE}" DIRECTORY)
set(expected_errors_file
  "${fixture_directory}/${fixture_name}.expected-errors")
if(EXISTS "${expected_errors_file}")
  file(STRINGS "${expected_errors_file}" expected_errors)
  foreach(expected IN LISTS expected_errors)
    if(expected STREQUAL "" OR expected MATCHES "^#")
      continue()
    endif()
    string(FIND "${unexpected_output}" "${expected}" expected_at)
    if(expected_at EQUAL -1)
      # Not printed by the simulation: one the elaborate step printed (each
      # listed line still accounts for one printed report).
      string(FIND "${elaborate_output}" "${expected}" elaborate_at)
      if(NOT elaborate_at EQUAL -1)
        string(LENGTH "${expected}" expected_length)
        math(EXPR expected_end "${elaborate_at} + ${expected_length}")
        string(SUBSTRING "${elaborate_output}" 0 ${elaborate_at} expected_before)
        string(SUBSTRING "${elaborate_output}" ${expected_end} -1 expected_after)
        set(elaborate_output "${expected_before}${expected_after}")
        continue()
      endif()
      message(FATAL_ERROR
        "${fixture_name} did not print the expected report (or printed it "
        "fewer times than listed):\n${expected}\n"
        "output:\n${step_output}\nworkspace: ${workspace}")
    endif()
    # This listed line accounts for one printed report.
    string(LENGTH "${expected}" expected_length)
    math(EXPR expected_end "${expected_at} + ${expected_length}")
    string(SUBSTRING "${unexpected_output}" 0 ${expected_at} expected_before)
    string(SUBSTRING "${unexpected_output}" ${expected_end} -1 expected_after)
    set(unexpected_output "${expected_before}${expected_after}")
  endforeach()
endif()
if(unexpected_output MATCHES "(error|failure|fatal)\\[")
  message(FATAL_ERROR
    "${fixture_name} reported an error:\n${step_output}\nworkspace: ${workspace}")
endif()
if(no_warnings AND step_output MATCHES "warning\\[")
  message(FATAL_ERROR
    "${fixture_name} printed a warning:\n${step_output}\nworkspace: ${workspace}")
endif()
# VHDL reports print as "<location>: note[FSIM-HDL-REPORT]: PASS".
if(NOT step_output MATCHES "(^|\n|: )PASS(\r?\n|$)")
  message(FATAL_ERROR
    "${fixture_name} did not print PASS:\n${step_output}\nworkspace: ${workspace}")
endif()

# Gate lanes run each design twice (owner D4, 12-16): the second simulation
# starts from what the first kept in the workspace (the kernel image, bodies
# and generated code), must pass the same checks and must print what the
# first printed (a simulation prints no timing; only fsim's opt-in profile
# lines are left out). A cached run once read a procedure's signal
# parameter's 'EVENT from the wrong history and hung (443a18fc).
if(DEFINED ENV{FSIM_TEST_RERUN} AND NOT "$ENV{FSIM_TEST_RERUN}" STREQUAL "0")
  function(rerun_comparable text out)
    string(REGEX REPLACE "(^|\n)(FSIM-PHASE|FSIM-PROFILE|fsim-profile:|fsim-kernel:)[^\n]*" ""
      text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
  endfunction()
  set(first_output "${step_output}")
  run_step(simulate-again simulate --engine "${FSIM_ENGINE}")
  if(step_output MATCHES "(error|failure|fatal)\\[" AND NOT EXISTS "${expected_errors_file}")
    message(FATAL_ERROR
      "${fixture_name} reported an error on its second run:\n${step_output}\nworkspace: ${workspace}")
  endif()
  if(NOT step_output MATCHES "(^|\n|: )PASS(\r?\n|$)")
    message(FATAL_ERROR
      "${fixture_name} did not print PASS on its second run:\n${step_output}\nworkspace: ${workspace}")
  endif()
  rerun_comparable("${first_output}" first_comparable)
  rerun_comparable("${step_output}" again_comparable)
  if(NOT first_comparable STREQUAL again_comparable)
    message(FATAL_ERROR
      "${fixture_name}: the second run printed something else.\nfirst:\n${first_output}\n"
      "second:\n${step_output}\nworkspace: ${workspace}")
  endif()
endif()

# Passed: remove this run's workspaces (a failure above keeps them).
fsim_test_workspace_cleanup()
