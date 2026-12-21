# SPDX-License-Identifier: Apache-2.0
#
# The tops of a compliance file: one rule for every runner that elaborates
# the tops a file's header names (run_compliance.cmake, the run-time and
# elaboration error runners).
#
# A top is its design unit and, for a VHDL entity, its architecture: `e`,
# `work.e`, `e(a)`. Its identity drops the library (`work.`) and, in a VHDL
# file, folds case (IEEE 1076-2019 15.4); an extended identifier's
# backslashes read as `/`. Owner decision 2026-12-21: two architectures of
# one entity are two tops (`e(a1) e(a2)`). Refused, each would run a design
# twice or one never: a top named twice, and a unit that is a top several
# times while one of them names no architecture (`e(a) e`).

# The functions keep the policies they are defined under: IN_LIST is an
# operator also in a runner run as a script, and the includer's policies stay
# as they were.
cmake_policy(PUSH)
cmake_policy(SET CMP0057 NEW)

# fsim_compliance_fold(<fixture> <text> <out>): <text> as the file's names
# compare: an extended identifier's backslashes read as `/` and, in a VHDL
# file, case folded. The one rule for the tops and the sections' units.
function(fsim_compliance_fold fixture text out)
  string(REPLACE "\\" "/" text "${text}")
  if(NOT fixture MATCHES "\\.sv$|\\.v$")
    string(TOLOWER "${text}" text)
  endif()
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

# fsim_compliance_top_identity(<fixture> <top> <out_identity> <out_unit>)
function(fsim_compliance_top_identity fixture top out_identity out_unit)
  string(REGEX REPLACE "^[A-Za-z_][A-Za-z0-9_]*\\.(.+)$" "\\1" identity "${top}")
  fsim_compliance_fold("${fixture}" "${identity}" identity)
  string(REGEX REPLACE "\\([^()]*\\)$" "" unit "${identity}")
  set(${out_identity} "${identity}" PARENT_SCOPE)
  set(${out_unit} "${unit}" PARENT_SCOPE)
endfunction()

# fsim_compliance_check_tops(<fixture> <out_units> <top>...): fails the run on
# a top named twice or a unit with an unnamed and another top; sets
# <out_units> to the distinct units, in header order.
function(fsim_compliance_check_tops fixture out_units)
  set(identities "")
  set(units "")
  foreach(top IN LISTS ARGN)
    fsim_compliance_top_identity("${fixture}" "${top}" identity unit)
    if(identity IN_LIST identities)
      message(FATAL_ERROR "${fixture}: top '${identity}' is named twice")
    endif()
    list(APPEND identities "${identity}")
    if(NOT unit IN_LIST units)
      list(APPEND units "${unit}")
      set(uses_${unit} 0)
      set(unnamed_${unit} FALSE)
    endif()
    # Counted, not listed: an empty list element (an unnamed architecture)
    # would depend on the caller's CMP0007 setting.
    math(EXPR uses_${unit} "${uses_${unit}} + 1")
    if(identity STREQUAL unit)
      set(unnamed_${unit} TRUE)
    endif()
  endforeach()
  foreach(unit IN LISTS units)
    if(uses_${unit} GREATER 1 AND unnamed_${unit})
      message(FATAL_ERROR "${fixture}: unit '${unit}' is a top ${uses_${unit}} times; "
        "each of its tops names its architecture")
    endif()
  endforeach()
  set(${out_units} "${units}" PARENT_SCOPE)
endfunction()
cmake_policy(POP)
