# SPDX-License-Identifier: Apache-2.0
#
# Contextual subprogram programs (REPLAN R3): a subprogram whose signal
# formals (VHDL signal formals of any mode, IEEE 1076-2008 4.2.2.3, driven by
# the calling process, 10.5.2.1; SystemVerilog `const ref`, IEEE 1800-2023
# 13.5.2) are bound to whole signals or constant parts of them is lowered
# once per declared shape (and part) and invoked with the signals each call
# binds. The reports of every engine, with and without
# FSIM_SHARED_SUBPROGRAMS=1, must equal the values nvc 1.23.1 (VHDL) and
# Vivado xsim 2025.2.1 (SystemVerilog) print; with sharing, the hir-frames
# trace must show the shared programs: two for the VHDL procedure (x and y
# share one shape, z has its own), four for the procedures driving their
# signal formals, six for the procedures given record and array elements,
# three each for the procedures waiting on their formals (the wait cases also check that
# a part of a signal is sensitive to its own events only, IEEE 1076-2008 10.2,
# 11.3),
# four for the programs the static kernel runs with their slots bound per
# activation (REPLAN R3 step 4a), one for the program run natively
# (step 4a-2), six for the programs querying their formals' signal
# attributes and one for such a program run natively (step 4b), two for
# the 'LAST_VALUE of indexed and sliced formals, four for the programs
# waiting on their formals in the kernel (step 4c), none for a process's
# timed wait on a record element, six and four for the procedures driving
# their formals in the kernel (step 4d: one program member per invoking
# process; a resolved actual other than the representative runs
# generically, a driver with the process's own projected transactions
# assigns through its waveform, step 4d-2), two for
# such procedures run natively, eleven and three for the procedures making
# later transactions on their formals (step 4d-2: delays, transport,
# rejection, waveforms and dynamic-index elements on the invoking process's
# waveform; the second run natively), one for a driving procedure with a
# container register invoked from two processes (budget 0), one for a
# shared procedure waiting under a process's own procedure (budget 0) and
# one for two processes parked in a shared procedure (budget 0, native),
# one per protected method and constant actual for the methods of four
# objects of one protected type, with a heap and a private protected object
# of their own, reached through container slots (REPLAN R4: key part 32
# names each private variable by its declaration, so no program is any one
# object's; the kernel binds the slots per activation), and at budget 0
# exactly one per method: a call from outside the type and one from within
# its body run the same method body (5.6.3), one frame and key,
# for procedures with protected-type formals, per procedure and pattern of
# actuals sharing an object or a heap owner (key part 15 names each formal's
# actual by its protected type; take_both has three: two package objects,
# a package object and a process variable, one object for both),
# six for the nested subprograms of three package subprograms reaching
# the variables and formals of the activations enclosing them through
# window registers (REPLAN R4 static link; key part 40 names each enclosing
# frame's key, budget 0; values: nvc 1.23.1 and Vivado xsim 2025.2.1;
# the kernel passes the windows of each invocation of a nested program as
# copies in and out, 38 in all),
# one for the nested string function of a procedure, called from its
# declarations' initializers before and after a later string variable and
# from its statements (windows: the enclosing declarations preceding the
# nested body only, IEEE 1076-2008 12.2, 12.3; six window bindings),
# nine for subprograms nested in protected methods and in a procedure
# with an inout LINE formal (the object's private variables, and a private
# protected object, through the nested program's own frame and container
# slots and the method's registers through windows, 5.6.2; a LINE variable
# or formal with its bounds and access value as windows, 16.4; 46 window
# bindings),
# three for the methods of a compilation-unit class called from three
# instances (the object handle an argument; key part 34; values: Vivado
# xsim 2025.2.1),
# one for a module function drawing $urandom from two processes (each
# call advances the invoking process's stream, IEEE 1800-2023 18.14),
# four for the interface functions naming no interface object, one per
# method and interface specialization (two instances of bus_if #(8) share;
# key part 42, the overlay class; 25.7), the methods naming the instance's
# objects staying in line, one for an architecture function naming nothing
# of its entity or architecture called from three instances (REPLAN R5 S5,
# key part 43; one naming the entity's generic stays in line; values: nvc
# 1.23.1), ten for the methods of two specializations of a
# parameterized compilation-unit class (one per method and specialization,
# 8.25; key part 34), two for package tasks without timing controls called
# from three processes (13.3),
# one for a procedure driving its signal formal, called by a process that
# also writes that signal and another before the call: the process has one
# driver of it (IEEE 1076-2008 14.7.2; a second, idle one would resolve
# '1' with '0' to 'X'; values: nvc 1.23.1 and Vivado xsim 2025.2.1),
# nine (six at budget 0) package programs for procedures and functions that
# reach themselves through other programs (IEEE 1076-2008 4.2.1: ping and
# pong, one using a LINE, lowered once in line and again as one recursive
# program that invokes itself; a recursive call takes no static actual
# value, so no frame per value), a record formal taking its element
# constraints from the actual (4.2.2.2) and a protected method allocating
# in an access type of its protected body, a heap of its own per
# activation (5.4.1, 5.6.2; key part 34; at budget 0 its three calls bind
# container slots in the kernel; values: nvc 1.23.1 and Vivado xsim
# 2025.2.1),
# one for the SystemVerilog `const ref` function and one for
# the `const ref` task (a and b share each), and none for functions writing
# through a plain `ref` (not read-only).

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/FsimTestWorkspace.cmake")

if(NOT DEFINED FSIM_EXECUTABLE OR NOT EXISTS "${FSIM_EXECUTABLE}")
  message(FATAL_ERROR "FSIM_EXECUTABLE must name the built fsim command")
endif()
if(NOT DEFINED FSIM_FIXTURE_DIR OR NOT IS_DIRECTORY "${FSIM_FIXTURE_DIR}")
  message(FATAL_ERROR "FSIM_FIXTURE_DIR must name the contextual subprogram fixture directory")
endif()
foreach(variable IN ITEMS FSIM_STATIC_KERNEL FSIM_KERNEL_VERIFY
    FSIM_PROFILE_PHASES FSIM_PROFILE_KERNEL FSIM_VERIFY_ARTIFACT
    FSIM_SHARED_SUBPROGRAMS FSIM_TRACE FSIM_HIR_VHDL_PARAMETER_UNIT_BUDGET)
  unset(ENV{${variable}})
endforeach()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef workspace_id)
set(workspace "${CMAKE_CURRENT_BINARY_DIR}/fsim-contextual-subprograms-${workspace_id}")
fsim_test_workspace("${workspace}")

function(run_fsim_step CASE_DIR STEP_NAME)
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${CASE_DIR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr)
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR
      "${STEP_NAME} failed (${result})\n"
      "stdout:\n${stdout}\nstderr:\n${stderr}\nworkspace: ${CASE_DIR}")
  endif()
  # The reports, in sorted order (processes of one time step may report in
  # either order).
  string(REGEX MATCHALL "ctx [a-z0-9]+=[0-9a-f]+" reports "${stdout}\n${stderr}")
  list(SORT reports)
  list(JOIN reports ";" reports)
  set(${STEP_NAME}_reports "${reports}" PARENT_SCOPE)
  # The shared programs the elaboration made (FSIM_TRACE=hir-frames).
  string(REGEX MATCHALL "shared-subprogram new [^\n]*" programs "${stderr}")
  set(${STEP_NAME}_programs "${programs}" PARENT_SCOPE)
endfunction()

# Each case: name|source|top|compile options (',' separated, '-' for
# none)|expected reports (sorted, ',' separated)|shared programs|key part
# naming the signal actual (10: a VHDL signal formal, 18: a ref signal)
# [|the static kernel's profile with sharing ('&' separated texts,
# FSIM_PROFILE_KERNEL; REPLAN R3 step 4: compiled bodies bound per
# activation, generic only for actuals stored unlike the representative)
# [|flags, '&' separated: aot (elaborated ahead of time, so the native
# units run), b0 (elaborated with the parameter-unit budget 0: generic
# bodies, REPLAN R0)]].
set(cases
  "count_ones|count_ones.vhd|work.tb|--standard,2008|ctx w0=7,ctx w1=1,ctx x2=4,ctx x=3,ctx y=7,ctx z=2|2|10"
  "native_vector|native_vector.vhd|work.tb|--standard,2008|ctx u=3,ctx x=3,ctx y=7|2|10"
  "out_formal|out_formal.vhd|work.tb|--standard,2008|ctx x=10,ctx y=6|2|10"
  "procedure_drivers|procedure_drivers.vhd|work.tb|--standard,2008|ctx a=3232,ctx b=3322,ctx bus=2443|4|10"
  "signal_parts|signal_parts.vhd|work.tb|--standard,2008|ctx a1=232323,ctx a2=323222,ctx c=2323,ctx s1=3,ctx s2=2|6|10"
  "wait_until_parts|wait_until_parts.vhd|work.tb|--standard,2008|ctx r=11,ctx v=11|0|10"
  "procedure_waits|procedure_waits.vhd|work.tb|--standard,2008|ctx e1=5,ctx e2=15,ctx h1=15,ctx o2=15|3|10"
  "procedure_wait_on|procedure_wait_on.vhd|work.tb|--standard,2008|ctx o1=7,ctx o2=7,ctx r1=11,ctx s1=0|3|10"
  "wait_on_parts_timed|wait_on_parts_timed.vhd|work.tb|--standard,2008|ctx d2=11,ctx f1=31,ctx f2=5,ctx g2=41,ctx u1=11|3|10"
  "process_all_parts|process_all_parts.vhd|work.tb|--standard,2008|ctx a0=11,ctx a7=00,ctx l0=1,ctx l7=1,ctx w7=1|0|10"
  "kernel_reads|kernel_reads.vhd|work.tb|--standard,2008|ctx a1=08,ctx a2=41,ctx a3=08,ctx b1=61,ctx b2=44,ctx b3=60,ctx o1=0,ctx o2=96,ctx p1=3,ctx p2=95|4|10|contextual_activations=22 contextual_generic=6"
  "kernel_native|kernel_native.vhd|work.tb|--standard,2008|ctx sa=500000,ctx sb=1500000,ctx sc=200000|1|10|contextual_activations=300000 contextual_generic=0&native_units=4|aot"
  "kernel_attributes|kernel_attributes.vhd|work.tb|--standard,2008|ctx ac=2,ctx ad=1,ctx ea=3,ctx eb=3,ctx la=1,ctx lb=1,ctx ta=6,ctx tb=5,ctx tc=6,ctx td=8,ctx xa=13,ctx xb=01|6|10|contextual_activations=65 contextual_generic=0"
  "kernel_attributes_native|kernel_attributes_native.vhd|work.tb|--standard,2008|ctx sa=169115800,ctx sa=169160000,ctx sb=171515400,ctx sb=171560000,ctx sc=84479920,ctx sc=84480000|1|10|contextual_activations=720120 contextual_generic=0&native_units=4|aot"
  "kernel_writes|kernel_writes.vhd|work.tb|--standard,2008|ctx bus=3423,ctx bv=255,ctx edges=4,ctx x=50,ctx y=15,ctx z=5|6|10|contextual_activations=20 contextual_generic=0"
  "kernel_write_drivers|kernel_write_drivers.vhd|work.tb|--standard,2008|ctx r=21,ctx x=3|4|10|contextual_activations=6 contextual_generic=1"
  "kernel_writes_native|kernel_writes_native.vhd|work.tb|--standard,2008|ctx sv=15992,ctx sx=101949000,ctx sy=201899|2|10|contextual_activations=300000 contextual_generic=0&native_units=5|aot"
  "kernel_writes_delayed|kernel_writes_delayed.vhd|work.tb|--standard,2008|ctx c=6,ctx ea=10,ctx eb=10,ctx ec=3,ctx eg=1,ctx er=4,ctx g=1,ctx r=2,ctx va=11111111,ctx vb=11110100|11|10|contextual_activations=37 contextual_generic=0"
  "kernel_writes_delayed_native|kernel_writes_delayed_native.vhd|work.tb|--standard,2008|ctx sv=14000,ctx sx=101949000,ctx sy=136863375|3|10|contextual_activations=300000 contextual_generic=0&native_units=6|aot"
  "kernel_write_containers|kernel_write_containers.vhd|work.tb|--standard,2008|ctx x=11000011,ctx y=01111110|1|10|contextual_activations=4 contextual_generic=0|b0"
  "callable_frame_invoke|callable_frame_invoke.vhd|work.tb|--standard,2008|ctx t=56,ctx total=78|1|10|contextual_activations=3 contextual_generic=0|b0"
  "kernel_parked_strings|kernel_parked_strings.vhd|work.tb|--standard,2008|ctx t1=790400,ctx t2=742800|1|10|contextual_activations=700 contextual_generic=0|aot&b0"
  "element_last_value|element_last_value.vhd|work.tb|--standard,2008|ctx a0=0,ctx a1=0,ctx al=10,ctx b0=1,ctx bl=01,ctx fl=10|2|10|contextual_activations=3 contextual_generic=0"
  "kernel_waits|kernel_waits.vhd|work.tb|--standard,2008|ctx pa=4000,ctx pb=3000,ctx px=2000,ctx pxt=20000,ctx th=2499,ctx tm=2501|4|10|contextual_activations=4 contextual_generic=0"
  "timed_wait_part|timed_wait_part.vhd|work.tb|--standard,2008|ctx n=50,ctx t10=50,ctx t11=57,ctx t12=60,ctx t1=7,ctx t2=10,ctx t3=17,ctx t4=20,ctx t5=27,ctx t6=30,ctx t7=37,ctx t8=40,ctx t9=47|0|10"
  "protected_slots|protected_slots.vhd|work.protected_slots|--standard,2008|ctx ae=3,ctx ag=19007,ctx al=19,ctx an=1,ctx be=3,ctx bg=102001,ctx bl=102,ctx bn=1,ctx ce=1,ctx cg=3003,ctx cl=3,ctx cn=1,ctx me=3,ctx mg=15002,ctx ml=15,ctx mn=1|24|32|container_slot_activations=49"
  "protected_slots_b0|protected_slots.vhd|work.protected_slots|--standard,2008|ctx ae=3,ctx ag=19007,ctx al=19,ctx an=1,ctx be=3,ctx bg=102001,ctx bl=102,ctx bn=1,ctx ce=1,ctx cg=3003,ctx cl=3,ctx cn=1,ctx me=3,ctx mg=15002,ctx ml=15,ctx mn=1|10|32|container_slot_activations=49|b0"
  "protected_formals|protected_formals.vhd|work.protected_formals|--standard,2008|ctx 1h=1,ctx 1k=4,ctx 1m=1222,ctx 2h=0,ctx 2k=3,ctx 2m=111,ctx 3h=4,ctx 3k=9,ctx 3m=122334445,ctx b1=9,ctx b2=6,ctx g1=2,ctx g2=1,ctx mh=3,ctx mk=5,ctx mm=12334|8|15|container_slot_activations=82"
  "protected_formals_b0|protected_formals.vhd|work.protected_formals|--standard,2008|ctx 1h=1,ctx 1k=4,ctx 1m=1222,ctx 2h=0,ctx 2k=3,ctx 2m=111,ctx 3h=4,ctx 3k=9,ctx 3m=122334445,ctx b1=9,ctx b2=6,ctx g1=2,ctx g2=1,ctx mh=3,ctx mk=5,ctx mm=12334|5|15|container_slot_activations=82|b0"
  "nested_static_link|nested_static_link.vhd|work.nested_static_link|--standard,2008|ctx p1depth=60,ctx p1inner=34,ctx p1outer=15,ctx p1reca=6,ctx p1recb=15,ctx p1sum=15,ctx p1text=994,ctx p1total=15,ctx p2depth=10,ctx p2inner=52,ctx p2outer=23,ctx p2reca=10,ctx p2recb=35,ctx p2sum=35,ctx p2text=1014,ctx p2total=35|6|40|window_activations=38&deopts=0|b0"
  "nested_window_order|nested_window_order.vhd|work.nested_window_order|--standard,2008|ctx p1code=419,ctx p1total=297,ctx p2code=419,ctx p2total=291|1|40|window_activations=6&deopts=0|b0"
  "nested_protected_method|nested_protected_method.vhd|work.nested_protected_method|--standard,2008|ctx a2total=689,ctx adesc=11241,ctx aspread=55,ctx atotal=256,ctx bdesc=9738,ctx bspread=0,ctx btotal=57,ctx owner1=102,ctx owner2=334,ctx pair=13143,ctx stepv=31108|9|40|window_activations=46&deopts=0|b0"
  "const_ref|const_ref.sv|work.top|-|ctx a2=8,ctx a=3,ctx b2=7,ctx b=7,ctx f=00|1|18"
  "task_const_ref|task_const_ref.sv|work.top|-|ctx a2=8,ctx a=3,ctx b2=7,ctx b=7|1|18"
  "class_methods|class_methods.sv|work.top|-|ctx aacc=31810,ctx an=11,ctx apar=0,ctx atotal=24,ctx awrites=8,ctx bacc=62594,ctx bn=16,ctx bpar=0,ctx btotal=38,ctx bwrites=4,ctx cacc=31810,ctx cn=11,ctx cpar=0,ctx ctotal=24,ctx cwrites=8|3|34"
  "shared_random|shared_random.sv|work.top|-|ctx a=345921,ctx b=45693|1|36"
  "interface_methods|interface_methods.sv|work.top|-|ctx s=4989,ctx w=7|4|42"
  "architecture_functions|architecture_functions.vhd|work.top|--standard,2008|ctx g=676,ctx r=33|1|43"
  "recursive_programs|recursive_programs.vhd|work.top|--standard,2008|ctx e=0,ctx o=1,ctx p=399,ctx q=336,ctx s2=14,ctx s=53,ctx t=64|9|34"
  "repeated_drivers|repeated_drivers.vhd|work.top|--standard,2008|ctx s=3,ctx u=3|1|10"
  "recursive_programs_b0|recursive_programs.vhd|work.top|--standard,2008|ctx e=0,ctx o=1,ctx p=399,ctx q=336,ctx s2=14,ctx s=53,ctx t=64|6|34|container_slot_activations=3&deopts=0|b0"
  "specialized_class_methods|specialized_class_methods.sv|work.top|-|ctx r1=1118,ctx r2=480|10|34"
  "timing_free_tasks|timing_free_tasks.sv|work.top|-|ctx r1=8483,ctx r2=242,ctx r3=1121|2|34"
  "ref_write|ref_write.sv|work.top|-|ctx a1=6,ctx a2=7,ctx a3=42,ctx at=42,ctx b=11,ctx bump1=6,ctx bump2=7,ctx bumpb=11,ctx peek=42,ctx t=1,ctx v1=08,ctx v2=88,ctx v3=0f,ctx vv=0f,ctx w3=88|0|18")

foreach(entry IN LISTS cases)
  string(REPLACE "|" ";" parts "${entry}")
  list(GET parts 0 case)
  list(GET parts 1 source)
  list(GET parts 2 top)
  list(GET parts 3 options)
  list(GET parts 4 expected)
  list(GET parts 5 program_count)
  list(GET parts 6 key_part)
  list(LENGTH parts part_count)
  set(kernel_counts "")
  set(elaborate_mode --no-aot)
  if(part_count GREATER 7)
    list(GET parts 7 kernel_counts)
    string(REPLACE "&" ";" kernel_counts "${kernel_counts}")
  endif()
  set(budget_zero OFF)
  if(part_count GREATER 8)
    list(GET parts 8 flags)
    string(REPLACE "&" ";" flags "${flags}")
    list(FIND flags aot aot_at)
    if(NOT aot_at EQUAL -1)
      set(elaborate_mode)
    endif()
    list(FIND flags b0 budget_at)
    if(NOT budget_at EQUAL -1)
      set(budget_zero ON)
    endif()
  endif()
  if(options STREQUAL "-")
    set(options "")
  else()
    string(REPLACE "," ";" options "${options}")
  endif()
  string(REPLACE "," ";" expected "${expected}")
  set(case_dir "${workspace}/${case}")
  file(MAKE_DIRECTORY "${case_dir}")
  file(COPY_FILE "${FSIM_FIXTURE_DIR}/${source}" "${case_dir}/${source}")
  run_fsim_step("${case_dir}" compile compile -q ${options} "${source}")
  foreach(share IN ITEMS 0 1)
    set(ENV{FSIM_SHARED_SUBPROGRAMS} ${share})
    set(ENV{FSIM_TRACE} hir-frames)
    if(budget_zero)
      set(ENV{FSIM_HIR_VHDL_PARAMETER_UNIT_BUDGET} 0)
    endif()
    run_fsim_step("${case_dir}" elaborate elaborate -q ${top} ${elaborate_mode})
    unset(ENV{FSIM_HIR_VHDL_PARAMETER_UNIT_BUDGET})
    unset(ENV{FSIM_TRACE})
    unset(ENV{FSIM_SHARED_SUBPROGRAMS})
    if(share)
      set(shared 0)
      foreach(program IN LISTS elaborate_programs)
        # (A part with no value, such as the package body's, ends at the
        # next '|'.)
        if(program MATCHES "\\|${key_part}[|:]")
          math(EXPR shared "${shared} + 1")
        endif()
      endforeach()
      if(NOT shared EQUAL program_count)
        message(FATAL_ERROR
          "${case}: ${shared} contextual programs (key part ${key_part}), "
          "expected ${program_count}\ntrace:\n${elaborate_programs}\n"
          "workspace: ${case_dir}")
      endif()
    endif()
    foreach(engine IN ITEMS interpreter v4)
      run_fsim_step("${case_dir}" run simulate --engine ${engine})
      if(NOT "${run_reports}" STREQUAL "${expected}")
        message(FATAL_ERROR
          "${case} (FSIM_SHARED_SUBPROGRAMS=${share}, ${engine}): reports "
          "differ\nExpected: ${expected}\nActual:   ${run_reports}\n"
          "workspace: ${case_dir}")
      endif()
    endforeach()
    if(share AND NOT kernel_counts STREQUAL "")
      set(ENV{FSIM_PROFILE_KERNEL} 1)
      execute_process(
        COMMAND "${FSIM_EXECUTABLE}" simulate --engine v4
        WORKING_DIRECTORY "${case_dir}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr)
      unset(ENV{FSIM_PROFILE_KERNEL})
      foreach(count IN LISTS kernel_counts)
        # FSIM_TEST_BYTECODE_ONLY=1: the gate's bytecode lane holds every
        # template on the bytecode tier (FSIM_STATIC_KERNEL_LAZY_RUNS), so
        # no native unit compiles; every other check still runs.
        if("$ENV{FSIM_TEST_BYTECODE_ONLY}" STREQUAL "1"
           AND count MATCHES "^native_units=")
          continue()
        endif()
        string(FIND "${stdout}\n${stderr}" "${count}" found)
        if(NOT result EQUAL 0 OR found EQUAL -1)
          message(FATAL_ERROR
            "${case}: kernel counts differ (expected '${count}')\n"
            "${stderr}\nworkspace: ${case_dir}")
        endif()
      endforeach()
    endif()
  endforeach()
endforeach()

# Passed: remove this run's workspaces (a failure above keeps them).
fsim_test_workspace_cleanup()
