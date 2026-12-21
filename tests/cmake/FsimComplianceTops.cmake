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

# fsim_compliance_top_identity(<fixture> <top> <out_identity> <out_unit>)
function(fsim_compliance_top_identity fixture top out_identity out_unit)
  string(REGEX REPLACE "^[A-Za-z_][A-Za-z0-9_]*\\.(.+)$" "\\1" identity "${top}")
  string(REPLACE "\\" "/" identity "${identity}")
  if(NOT fixture MATCHES "\\.sv$|\\.v$")
    string(TOLOWER "${identity}" identity)
  endif()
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
    endif()
    set(architecture "")
    if(NOT identity STREQUAL unit)
      set(architecture "${identity}")
    endif()
    list(APPEND unit_tops_${unit} "${architecture}")
  endforeach()
  foreach(unit IN LISTS units)
    list(LENGTH unit_tops_${unit} uses)
    if(uses GREATER 1 AND "" IN_LIST unit_tops_${unit})
      message(FATAL_ERROR "${fixture}: unit '${unit}' is a top ${uses} times; "
        "each of its tops names its architecture")
    endif()
  endforeach()
  set(${out_units} "${units}" PARENT_SCOPE)
endfunction()
cmake_policy(POP)
