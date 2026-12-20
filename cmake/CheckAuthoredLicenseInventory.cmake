# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.28)

if(NOT DEFINED FSIM_SOURCE_DIR OR NOT IS_DIRECTORY "${FSIM_SOURCE_DIR}")
  message(FATAL_ERROR "FSIM_SOURCE_DIR must name the source tree")
endif()

set(FSIM_MANIFEST
  "${FSIM_SOURCE_DIR}/packaging/source-package-manifest.txt")
if(NOT EXISTS "${FSIM_MANIFEST}")
  message(FATAL_ERROR "source-package manifest is missing")
endif()
file(STRINGS "${FSIM_MANIFEST}" FSIM_PACKAGED_PATHS)

# The authored part of the package: its top-level files and owned
# directories (cmake/FsimSourcePackage.cmake) less those it does not write.
include("${FSIM_SOURCE_DIR}/cmake/FsimSourcePackage.cmake")
set(FSIM_AUTHORED_TOP_FILES ${FSIM_SOURCE_PACKAGE_TOP_FILES})
set(FSIM_AUTHORED_ROOTS ${FSIM_SOURCE_PACKAGE_OWNED_ROOTS})
list(REMOVE_ITEM FSIM_AUTHORED_TOP_FILES ${FSIM_SOURCE_PACKAGE_NOT_AUTHORED})
list(REMOVE_ITEM FSIM_AUTHORED_ROOTS ${FSIM_SOURCE_PACKAGE_NOT_AUTHORED})

# Guard (tests/CMakeLists.txt): FSIM_LICENSE_CORRUPT_PATH names one packaged
# path whose notice is read as missing, to show the check fires.
set(FSIM_AUTHORED_COUNT 0)
foreach(FSIM_RELATIVE IN LISTS FSIM_PACKAGED_PATHS)
  if(FSIM_RELATIVE STREQUAL "" OR FSIM_RELATIVE MATCHES "^#")
    continue()
  endif()
  string(REGEX REPLACE "/.*$" "" FSIM_TOP_ENTRY "${FSIM_RELATIVE}")
  if(FSIM_TOP_ENTRY STREQUAL FSIM_RELATIVE)
    if(NOT FSIM_RELATIVE IN_LIST FSIM_AUTHORED_TOP_FILES)
      continue()
    endif()
  elseif(NOT FSIM_TOP_ENTRY IN_LIST FSIM_AUTHORED_ROOTS)
    continue()
  endif()
  if(FSIM_RELATIVE MATCHES "^tests/fuzz/corpus/"
      OR FSIM_RELATIVE STREQUAL
         "examples/three_language_hierarchy/three_language.vcd")
    continue()
  endif()
  set(FSIM_FILE "${FSIM_SOURCE_DIR}/${FSIM_RELATIVE}")
  if(NOT EXISTS "${FSIM_FILE}" OR IS_DIRECTORY "${FSIM_FILE}")
    message(FATAL_ERROR "packaged authored file is missing: ${FSIM_RELATIVE}")
  endif()
  file(READ "${FSIM_FILE}" FSIM_PREFIX LIMIT 4096)
  set(FSIM_CORRUPTED FALSE)
  if(DEFINED FSIM_LICENSE_CORRUPT_PATH
     AND FSIM_RELATIVE STREQUAL FSIM_LICENSE_CORRUPT_PATH)
    set(FSIM_PREFIX "")
    set(FSIM_CORRUPTED TRUE)
  endif()
  string(FIND "${FSIM_PREFIX}" "SPDX-License-Identifier: Apache-2.0"
    FSIM_APACHE_OFFSET)
  if(FSIM_APACHE_OFFSET EQUAL -1)
    # Data files (golden outputs, benchmark tables) carry their notice in a
    # REUSE-style `.license` companion.
    if(NOT FSIM_CORRUPTED AND EXISTS "${FSIM_FILE}.license")
      file(READ "${FSIM_FILE}.license" FSIM_COMPANION_LICENSE)
      if(FSIM_COMPANION_LICENSE STREQUAL
          "SPDX-License-Identifier: Apache-2.0\n")
        math(EXPR FSIM_AUTHORED_COUNT "${FSIM_AUTHORED_COUNT} + 1")
        continue()
      endif()
    endif()
    string(FIND "${FSIM_PREFIX}"
      "SPDX-License-Identifier: LicenseRef-IEEE-1800" FSIM_IEEE_OFFSET)
    if((NOT FSIM_RELATIVE STREQUAL "include/vpi_user.h"
        AND NOT FSIM_RELATIVE STREQUAL "include/sv_vpi_user.h")
       OR FSIM_IEEE_OFFSET EQUAL -1)
      message(FATAL_ERROR
        "packaged authored file lacks an approved SPDX notice: ${FSIM_RELATIVE}")
    endif()
  endif()
  math(EXPR FSIM_AUTHORED_COUNT "${FSIM_AUTHORED_COUNT} + 1")
endforeach()

if(FSIM_AUTHORED_COUNT LESS 1)
  message(FATAL_ERROR "source-package manifest has no authored files")
endif()
file(READ "${FSIM_SOURCE_DIR}/LICENSE" FSIM_LICENSE_PREFIX LIMIT 256)
if(NOT FSIM_LICENSE_PREFIX MATCHES "Apache License")
  message(FATAL_ERROR "repository LICENSE is not the reviewed Apache license")
endif()

message(STATUS
  "authored license inventory: ${FSIM_AUTHORED_COUNT} packaged authored files have approved SPDX notices")
