# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.28)

# Public headers (include/) must not include Boost. Boost.PFR is a private
# compile-time dependency (CMakeLists.txt, fsim_boost_pfr_headers): a build
# without a system Boost fetches it and gives its include path only to the
# targets that link fsim_boost_pfr_headers, so a public header that includes
# it breaks every consumer that does not. The one exception is the
# elaboration headers below: fsim_elaboration links fsim_boost_pfr_headers
# PUBLIC, so every consumer of them gets the path (Boost.Unordered tables,
# gate BE F-BE-G-PERFGEN, owner 12-04).
set(FSIM_BOOST_HEADER_EXCEPTIONS
  "include/fsim/elaboration/occurrence.hpp"
  "include/fsim/elaboration/elaborator.hpp")

if(NOT DEFINED FSIM_SOURCE_DIR)
  message(FATAL_ERROR "FSIM_SOURCE_DIR is required")
endif()

file(GLOB_RECURSE FSIM_PUBLIC_HEADERS
  "${FSIM_SOURCE_DIR}/include/*.h"
  "${FSIM_SOURCE_DIR}/include/*.hpp")
set(FSIM_OFFENDERS "")
foreach(FSIM_HEADER IN LISTS FSIM_PUBLIC_HEADERS)
  file(STRINGS "${FSIM_HEADER}" FSIM_BOOST_LINES
    REGEX "^[ \t]*#[ \t]*include[ \t]*[<\"]boost/")
  file(RELATIVE_PATH FSIM_RELATIVE "${FSIM_SOURCE_DIR}" "${FSIM_HEADER}")
  if(FSIM_BOOST_LINES AND NOT FSIM_RELATIVE IN_LIST FSIM_BOOST_HEADER_EXCEPTIONS)
    list(APPEND FSIM_OFFENDERS "${FSIM_RELATIVE}")
  endif()
endforeach()
if(FSIM_OFFENDERS)
  list(JOIN FSIM_OFFENDERS "\n  " FSIM_TEXT)
  message(FATAL_ERROR "public headers include Boost:\n  ${FSIM_TEXT}")
endif()

# Plugins (VPI, VHPI, DPI, PLI, SystemC/SCV, the C API) compile with no Boost
# path (owner 12-04): no header they include may reach an excepted header
# through quoted fsim includes.
file(GLOB FSIM_PLUGIN_ROOTS
  "${FSIM_SOURCE_DIR}/include/*.h"
  "${FSIM_SOURCE_DIR}/include/fsim/api.h"
  "${FSIM_SOURCE_DIR}/include/fsim/systemc_abi.h"
  "${FSIM_SOURCE_DIR}/include/fsim/systemc.hpp"
  "${FSIM_SOURCE_DIR}/include/fsim/systemc/*.hpp")
set(FSIM_PENDING "")
foreach(FSIM_ROOT IN LISTS FSIM_PLUGIN_ROOTS)
  file(RELATIVE_PATH FSIM_RELATIVE "${FSIM_SOURCE_DIR}" "${FSIM_ROOT}")
  list(APPEND FSIM_PENDING "${FSIM_RELATIVE}")
endforeach()
set(FSIM_SEEN "")
set(FSIM_PLUGIN_OFFENDERS "")
while(FSIM_PENDING)
  list(POP_FRONT FSIM_PENDING FSIM_CURRENT)
  if(FSIM_CURRENT IN_LIST FSIM_SEEN)
    continue()
  endif()
  list(APPEND FSIM_SEEN "${FSIM_CURRENT}")
  if(FSIM_CURRENT IN_LIST FSIM_BOOST_HEADER_EXCEPTIONS)
    list(APPEND FSIM_PLUGIN_OFFENDERS "${FSIM_CURRENT}")
    continue()
  endif()
  file(STRINGS "${FSIM_SOURCE_DIR}/${FSIM_CURRENT}" FSIM_INCLUDE_LINES
    REGEX "^[ \t]*#[ \t]*include[ \t]*\"fsim/[^\"]+\"")
  foreach(FSIM_LINE IN LISTS FSIM_INCLUDE_LINES)
    string(REGEX REPLACE "^[^\"]*\"([^\"]+)\".*$" "include/\\1"
      FSIM_TARGET "${FSIM_LINE}")
    if(EXISTS "${FSIM_SOURCE_DIR}/${FSIM_TARGET}")
      list(APPEND FSIM_PENDING "${FSIM_TARGET}")
    endif()
  endforeach()
endwhile()
if(FSIM_PLUGIN_OFFENDERS)
  list(JOIN FSIM_PLUGIN_OFFENDERS "\n  " FSIM_TEXT)
  message(FATAL_ERROR
    "plugin-facing headers reach Boost-including headers:\n  ${FSIM_TEXT}")
endif()
list(LENGTH FSIM_SEEN FSIM_SEEN_COUNT)
if(FSIM_SEEN_COUNT LESS 30)
  message(FATAL_ERROR "plugin header scan found too few headers (${FSIM_SEEN_COUNT})")
endif()
