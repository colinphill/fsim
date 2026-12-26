# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.28)

project(
  fsim
  VERSION 2026.0
  DESCRIPTION "Mixed-language compiled HDL simulator"
  LANGUAGES C CXX
)

# fsim has no C++ modules; without this, every compile of a changed source is
# preceded by a dependency scan of it.
if(NOT DEFINED CMAKE_CXX_SCAN_FOR_MODULES)
  set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
endif()

if(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(
    FATAL_ERROR
    "fsim currently supports only Windows and Linux x86-64 "
    "(detected ${CMAKE_SYSTEM_NAME})"
  )
endif()
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" FSIM_SYSTEM_PROCESSOR)
if(
  NOT CMAKE_SIZEOF_VOID_P EQUAL 8
  OR NOT FSIM_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|x64)$"
)
  message(
    FATAL_ERROR
    "fsim currently supports only Windows and Linux x86-64 "
    "(detected ${CMAKE_SYSTEM_PROCESSOR}, ${CMAKE_SIZEOF_VOID_P}-byte pointers)"
  )
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)
include(cmake/FsimWarnings.cmake)
include(cmake/FsimDebugFootprint.cmake)
include(cmake/FsimNativePlugin.cmake)
include(cmake/FsimDependencies.cmake)
include(cmake/FsimTcl.cmake)
include(cmake/FsimUvmSources.cmake)
include(cmake/FsimSystemCAccellera.cmake)
include(cmake/FsimScv.cmake)
include(cmake/FsimSqlite.cmake)
include(cmake/FsimLibffi.cmake)
include(cmake/FsimMimalloc.cmake)
include(cmake/FsimWindowsRuntime.cmake)
fsim_configure_windows_toolchain()

option(FSIM_BUILD_TESTS "Build fsim's unit and integration tests" ${BUILD_TESTING})
option(FSIM_BUILD_FUZZERS "Build Clang/libFuzzer targets" OFF)
option(FSIM_MIMALLOC
  "Allocate with the vendored mimalloc in the fsim executable" ON)
option(
  FSIM_ENABLE_ALLOCATION_PROFILING
  "Build instrumented CLI binaries for linked global new allocation diagnostics; use a separate build from Wall"
  OFF
)
option(FSIM_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
set(
  FSIM_LLVM_MODE
  "AUTO"
  CACHE STRING
  "LLVM backend selection: AUTO discovers LLVM 22.1.8, ON requires it, OFF disables it"
)
set_property(CACHE FSIM_LLVM_MODE PROPERTY STRINGS AUTO ON OFF)
set(
  FSIM_TCL_MODE
  "AUTO"
  CACHE STRING
  "Tcl interface selection: AUTO/ON discovers or downloads Tcl, OFF disables it"
)
set_property(CACHE FSIM_TCL_MODE PROPERTY STRINGS AUTO ON OFF)
set(
  FSIM_UVM_SOURCE_MODE
  "VENDORED"
  CACHE STRING
  "UVM sources: VENDORED (third_party/uvm-*), OFF, FETCH pinned Accellera archives, or ARCHIVE exact local archives"
)
set_property(CACHE FSIM_UVM_SOURCE_MODE PROPERTY STRINGS VENDORED OFF FETCH ARCHIVE)
set(
  FSIM_UVM_WORK_ROOT
  "${CMAKE_BINARY_DIR}/_deps/fsim_uvm"
  CACHE PATH
  "Isolated download, extraction, and manifest root for governed UVM sources"
)
set(
  FSIM_UVM_1_2_ARCHIVE
  ""
  CACHE FILEPATH
  "Predownloaded exact UVM 1.2 archive for FSIM_UVM_SOURCE_MODE=ARCHIVE"
)
set(
  FSIM_UVM_2020_3_1_ARCHIVE
  ""
  CACHE FILEPATH
  "Predownloaded exact UVM 2020.3.1 archive for FSIM_UVM_SOURCE_MODE=ARCHIVE"
)
fsim_uvm_configure_sources()

set(
  FSIM_SYSTEMC_3_0_2_ARCHIVE
  "${PROJECT_SOURCE_DIR}/third_party/systemc-3.0.2/systemc-3.0.2.tar.gz"
  CACHE FILEPATH
  "Offline official Accellera SystemC 3.0.2 source archive"
)
fsim_systemc_validate_archive("${FSIM_SYSTEMC_3_0_2_ARCHIVE}")
set(
  FSIM_SYSTEMC_WORK_ROOT
  "${CMAKE_BINARY_DIR}/_deps/fsim_systemc_3_0_2"
  CACHE PATH
  "Isolated extraction and manifest root for official SystemC 3.0.2"
)
fsim_systemc_add_official_runtime(
  "${FSIM_SYSTEMC_3_0_2_ARCHIVE}" "${FSIM_SYSTEMC_WORK_ROOT}")

set(
  FSIM_SCV_2_0_1_ARCHIVE
  "${PROJECT_SOURCE_DIR}/third_party/scv-2.0.1/scv-2.0.1.tar.gz"
  CACHE FILEPATH
  "Offline official Accellera SCV 2.0.1 source archive"
)
fsim_scv_validate_archive("${FSIM_SCV_2_0_1_ARCHIVE}")
set(
  FSIM_SCV_WORK_ROOT
  "${CMAKE_BINARY_DIR}/_deps/fsim_scv_2_0_1"
  CACHE PATH
  "Isolated extraction and manifest root for official SCV 2.0.1"
)
# The Windows SystemC package deliberately exposes SystemC::systemc as a
# static convenience launcher containing main(). fsim and its libraries own
# their entrypoints, so they must consume only the shared core/import target.
# Native sc_main executables continue to link SystemC::systemc explicitly.
if(WIN32)
  set(FSIM_SYSTEMC_INTERNAL_RUNTIME_TARGET
      "${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}")
else()
  set(FSIM_SYSTEMC_INTERNAL_RUNTIME_TARGET SystemC::systemc)
endif()

fsim_scv_add_official_runtime(
  "${FSIM_SCV_2_0_1_ARCHIVE}" "${FSIM_SCV_WORK_ROOT}")

add_library(
  fsim_systemc_accellera_runtime
  SHARED
  src/systemc/accellera_runtime.cpp
  src/systemc/accellera_compatibility.cpp
)
add_library(
  fsim::systemc_accellera_runtime
  ALIAS fsim_systemc_accellera_runtime
)
target_compile_features(fsim_systemc_accellera_runtime PRIVATE cxx_std_20)
target_compile_definitions(
  fsim_systemc_accellera_runtime
  PRIVATE
    "FSIM_SYSTEMC_RUNTIME_IDENTITY=\"${FSIM_SYSTEMC_RUNTIME_IDENTITY}\""
)
target_include_directories(
  fsim_systemc_accellera_runtime
  PRIVATE "${PROJECT_SOURCE_DIR}/include"
)
target_include_directories(
  fsim_systemc_accellera_runtime
  SYSTEM PRIVATE "${FSIM_SYSTEMC_OFFICIAL_SOURCE_DIR}/src"
)
target_link_libraries(
  fsim_systemc_accellera_runtime
  PRIVATE "${FSIM_SYSTEMC_INTERNAL_RUNTIME_TARGET}"
)
if(
  MSVC
  OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
)
  target_link_options(
    fsim_systemc_accellera_runtime
    INTERFACE /INCLUDE:fsim_systemc_accellera_runtime_identity
  )
else()
  target_link_options(
    fsim_systemc_accellera_runtime
    INTERFACE "LINKER:-u,fsim_systemc_accellera_runtime_identity"
  )
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(
      fsim_systemc_accellera_runtime
      INTERFACE "LINKER:--no-as-needed"
    )
  endif()
endif()
set_target_properties(
  fsim_systemc_accellera_runtime
  PROPERTIES
    VERSION "${FSIM_SYSTEMC_VERSION}"
    SOVERSION 3
)
if(WIN32)
  set_target_properties(
    fsim_systemc_accellera_runtime
    PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON
  )
endif()
if(NOT WIN32)
  set_target_properties(
    fsim_systemc_accellera_runtime
    PROPERTIES INSTALL_RPATH "$ORIGIN"
  )
  set(CMAKE_INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
endif()
fsim_enable_warnings(fsim_systemc_accellera_runtime)
fsim_configure_debug_footprint(fsim_systemc_accellera_runtime)

fsim_add_tf_link_surface(fsim_tf)

# The one process-wide Accellera runtime is linked by the SystemC bridge
# (fsim_systemc), its plug-in exports and the tests; fsim's other libraries
# load the bridge, and with it the runtime, only when a command touches
# SystemC (application_systemc_bridge.cpp). Upstream itself was created
# first, so the dependency cannot form a private or recursive runtime copy.

string(TOUPPER "${FSIM_LLVM_MODE}" FSIM_LLVM_MODE_NORMALIZED)
if(NOT FSIM_LLVM_MODE_NORMALIZED MATCHES "^(AUTO|ON|OFF)$")
  message(
    FATAL_ERROR
    "FSIM_LLVM_MODE must be AUTO, ON, or OFF (received '${FSIM_LLVM_MODE}')"
  )
endif()

set(FSIM_PRODUCTION_LLVM_VERSION "${FSIM_LLVM_VERSION}")
set(FSIM_WITH_LLVM OFF)
if(NOT FSIM_LLVM_MODE_NORMALIZED STREQUAL "OFF")
  if(FSIM_LLVM_MODE_NORMALIZED STREQUAL "ON")
    find_package(
      LLVM ${FSIM_PRODUCTION_LLVM_VERSION}
      EXACT
      CONFIG
      REQUIRED
    )
  else()
    find_package(
      LLVM ${FSIM_PRODUCTION_LLVM_VERSION}
      EXACT
      CONFIG
      QUIET
    )
  endif()

  if(LLVM_FOUND)
    if(NOT LLVM_PACKAGE_VERSION VERSION_EQUAL FSIM_PRODUCTION_LLVM_VERSION)
      message(
        FATAL_ERROR
        "fsim requires LLVM ${FSIM_PRODUCTION_LLVM_VERSION}; "
        "LLVMConfig.cmake reported ${LLVM_PACKAGE_VERSION}"
      )
    endif()
    set(FSIM_WITH_LLVM ON)
    message(STATUS "fsim LLVM backend: LLVM ${LLVM_PACKAGE_VERSION}")
  elseif(FSIM_LLVM_MODE_NORMALIZED STREQUAL "AUTO")
    message(
      STATUS
      "fsim LLVM backend disabled: LLVM ${FSIM_PRODUCTION_LLVM_VERSION} "
      "was not found (set LLVM_DIR or use -DFSIM_LLVM_MODE=ON to require it)"
    )
  endif()
else()
  message(STATUS "fsim LLVM backend disabled by FSIM_LLVM_MODE=OFF")
endif()

# Header-only Boost: portable owning-unit serialization uses Boost.PFR only as
# a compile-time aggregate field enumerator (no runtime ABI; field order is
# fixed by the fsim portable schema), and the elaboration occurrence and
# declaration-storage tables use Boost.Unordered open-addressing containers
# (gate BE F-BE-G-PERFGEN, owner 12-04). An installed Boost serves only from
# 1.91 on: 1.83's unordered_node_map corrupts a non-empty map that an empty
# one is copy-assigned to (owner 12-04: require 1.91+); otherwise the pinned
# Boost is fetched.
set(FSIM_BOOST_MINIMUM_VERSION 109100)
# Decided again on every configure: an installed Boost 1.91+ (found on the
# include path, or named by FSIM_BOOST_INSTALLED_INCLUDE_DIR) is used as is;
# otherwise the build fetches the pinned Boost, as CI does for Tcl (owner
# 12-05). A configured include directory is never trusted by itself.
find_path(FSIM_BOOST_INSTALLED_INCLUDE_DIR boost/pfr/core.hpp)
set(FSIM_BOOST_INSTALLED_VERSION 0)
if(FSIM_BOOST_INSTALLED_INCLUDE_DIR
    AND EXISTS "${FSIM_BOOST_INSTALLED_INCLUDE_DIR}/boost/version.hpp"
    AND EXISTS
      "${FSIM_BOOST_INSTALLED_INCLUDE_DIR}/boost/unordered/unordered_flat_set.hpp")
  file(STRINGS "${FSIM_BOOST_INSTALLED_INCLUDE_DIR}/boost/version.hpp"
    FSIM_BOOST_VERSION_LINE REGEX "^#define BOOST_VERSION [0-9]+")
  string(REGEX REPLACE "^#define BOOST_VERSION ([0-9]+).*$" "\\1"
    FSIM_BOOST_INSTALLED_VERSION "${FSIM_BOOST_VERSION_LINE}")
endif()
unset(FSIM_BOOST_FETCHED_SOURCE_DIR CACHE)
if(NOT FSIM_BOOST_INSTALLED_VERSION LESS FSIM_BOOST_MINIMUM_VERSION)
  set(FSIM_BOOST_PFR_INCLUDE_DIR "${FSIM_BOOST_INSTALLED_INCLUDE_DIR}"
    CACHE PATH "Boost.PFR include directory" FORCE)
else()
  if(FSIM_BOOST_INSTALLED_INCLUDE_DIR)
    message(STATUS "Boost at ${FSIM_BOOST_INSTALLED_INCLUDE_DIR} "
      "(${FSIM_BOOST_INSTALLED_VERSION}) is older than 1.91")
  endif()
  include(FetchContent)
  string(
    REPLACE "." "_"
    FSIM_BOOST_ARCHIVE_VERSION
    "${FSIM_BOOST_VERSION}"
  )
  FetchContent_Declare(
    fsim_boost
    URL
      "https://archives.boost.io/release/${FSIM_BOOST_VERSION}/source/boost_${FSIM_BOOST_ARCHIVE_VERSION}.tar.bz2"
    URL_HASH
      "SHA256=${FSIM_BOOST_SOURCE_SHA256}"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  message(
    STATUS
    "Boost 1.91+ was not found; fetching pinned Boost ${FSIM_BOOST_VERSION}"
  )
  FetchContent_MakeAvailable(fsim_boost)
  # The build-resource contract inspects the configured path from CMakeCache.
  set(FSIM_BOOST_PFR_INCLUDE_DIR "${fsim_boost_SOURCE_DIR}"
    CACHE PATH "Boost.PFR include directory" FORCE)
  # The offline packaging test hands this extracted pinned archive to the
  # package's own fetch (FETCHCONTENT_SOURCE_DIR_FSIM_BOOST).
  set(FSIM_BOOST_FETCHED_SOURCE_DIR "${fsim_boost_SOURCE_DIR}"
    CACHE INTERNAL "Extracted pinned Boost archive this build fetched")
endif()
if(NOT IS_ABSOLUTE "${FSIM_BOOST_PFR_INCLUDE_DIR}"
    OR NOT EXISTS "${FSIM_BOOST_PFR_INCLUDE_DIR}/boost/version.hpp")
  message(FATAL_ERROR "Boost include directory '${FSIM_BOOST_PFR_INCLUDE_DIR}' "
    "has no boost/version.hpp")
endif()
add_library(fsim_boost_pfr_headers INTERFACE)
target_include_directories(
  fsim_boost_pfr_headers
  SYSTEM INTERFACE "${FSIM_BOOST_PFR_INCLUDE_DIR}"
)

string(TOUPPER "${FSIM_TCL_MODE}" FSIM_TCL_MODE_NORMALIZED)
if(NOT FSIM_TCL_MODE_NORMALIZED MATCHES "^(AUTO|ON|OFF)$")
  message(
    FATAL_ERROR
    "FSIM_TCL_MODE must be AUTO, ON, or OFF "
    "(received '${FSIM_TCL_MODE}')"
  )
endif()

set(FSIM_WITH_TCL OFF)
set(FSIM_WITH_BUNDLED_TCL OFF)
if(NOT FSIM_TCL_MODE_NORMALIZED STREQUAL "OFF")
  find_package(TCL QUIET)
  set(FSIM_SYSTEM_TCL_SUPPORTED OFF)
  set(FSIM_SYSTEM_TCL_VERSION "")
  if(TCL_FOUND)
    list(GET TCL_INCLUDE_PATH 0 FSIM_SYSTEM_TCL_INCLUDE_PATH)
    fsim_tcl_version_is_supported(
      "${FSIM_SYSTEM_TCL_INCLUDE_PATH}"
      FSIM_SYSTEM_TCL_SUPPORTED
      FSIM_SYSTEM_TCL_VERSION
    )
    if(NOT FSIM_SYSTEM_TCL_SUPPORTED)
      message(
        STATUS
        "Ignoring incompatible system Tcl "
        "${FSIM_SYSTEM_TCL_VERSION}; fsim requires Tcl "
        "${FSIM_TCL_VERSION} or newer in the 9.0 release series"
      )
    endif()
  endif()
  if(TCL_FOUND AND FSIM_SYSTEM_TCL_SUPPORTED)
    add_library(fsim_tcl_dependency UNKNOWN IMPORTED GLOBAL)
    set_target_properties(
      fsim_tcl_dependency
      PROPERTIES
        IMPORTED_LOCATION "${TCL_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${TCL_INCLUDE_PATH}"
    )
    if(NOT WIN32 AND TCL_LIBRARY MATCHES "\\.a$")
      find_package(Threads REQUIRED)
      find_package(ZLIB REQUIRED)
      target_link_libraries(
        fsim_tcl_dependency
        INTERFACE
          Threads::Threads
          ZLIB::ZLIB
          "${CMAKE_DL_LIBS}"
          m
      )
    endif()
    message(
      STATUS
      "fsim Tcl interface: ${TCL_LIBRARY} "
      "(Tcl ${FSIM_SYSTEM_TCL_VERSION})"
    )
  else()
    message(
      STATUS
      "A compatible Tcl development package was not found; fetching Tcl "
      "${FSIM_TCL_VERSION}"
    )
    fsim_add_fetched_tcl()
    set(FSIM_WITH_BUNDLED_TCL ON)
  endif()
  set(FSIM_WITH_TCL ON)
else()
  message(STATUS "fsim Tcl interface disabled by FSIM_TCL_MODE=OFF")
endif()

set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN YES)

if(
  MSVC
  OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
)
  # Rich generated and template-heavy translation units throughout the
  # project can exceed COFF's default section limit in unoptimized builds.
  # Extended section numbering changes only the object container.
  add_compile_options(/bigobj)
endif()

function(fsim_configure_library target)
  target_compile_features(${target} PUBLIC cxx_std_20)
  target_include_directories(
    ${target}
    PUBLIC
      "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
      "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
  )
  fsim_enable_warnings(${target})
  fsim_configure_debug_footprint(${target})
endfunction()

# Subsystems are shared libraries, so executables, tests, the C API and the
# native code generator module share one copy of each. MSVC-style frontends
# (static subsystems: no dllimport annotations) are no longer supported;
# Windows builds use clang with the MinGW runtime.
if(
  MSVC
  OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
)
  message(FATAL_ERROR
    "MSVC-style compilers are no longer supported; build fsim on Windows "
    "with clang and the MinGW runtime (llvm-mingw)")
endif()
set(FSIM_SUBSYSTEM_LIBRARY_TYPE SHARED)

# EXPORT_LIST: the installed and packaged copy of the library (the shipped
# copy, linked once the shipped binaries are built) exports only what they
# call in it and its data objects (scripts/fsim_export_list.py). Every
# process that loads a library reads its export names, and most of a
# library's functions are called only inside it. The build tree's library
# exports every symbol, for tests.
# OWN_EXPORTS: the build tree's library exports every global symbol its own
# objects define, from a list made at link time (scripts/fsim_export_list.py
# --own-objects), instead of every symbol it links: static archives linked
# into it (LLVM components, TC1) stay its own on every platform (Windows:
# --export-all-symbols would export them all, past the 65,535 PE limit).
function(fsim_configure_subsystem_library target)
  cmake_parse_arguments(PARSE_ARGV 1 FSIM_LIBRARY "EXPORT_LIST;OWN_EXPORTS" "" "")
  fsim_configure_library(${target})
  if(NOT FSIM_SUBSYSTEM_LIBRARY_TYPE STREQUAL "SHARED")
    return()
  endif()
  if(FSIM_LIBRARY_EXPORT_LIST)
    set_property(GLOBAL APPEND PROPERTY FSIM_EXPORT_LIST_LIBRARIES ${target})
  endif()
  # Export every symbol, as static linking made every symbol reachable.
  # Clang keeps hidden symbols out of MinGW's automatic export, so the
  # visibility is default on every platform.
  set_target_properties(${target} PROPERTIES CXX_VISIBILITY_PRESET default)
  if(FSIM_LIBRARY_OWN_EXPORTS)
    if(WIN32)
      set(own "${PROJECT_BINARY_DIR}/export-lists/${target}-own.def")
      set(format def)
    else()
      set(own "${PROJECT_BINARY_DIR}/export-lists/${target}-own.map")
      set(format elf)
    endif()
    add_custom_command(
      TARGET ${target}
      PRE_LINK
      COMMAND "${FSIM_PYTHON_EXECUTABLE}" -I
        "${PROJECT_SOURCE_DIR}/scripts/fsim_export_list.py"
        --nm "${CMAKE_NM}" --format ${format} --output "${own}"
        --own-objects $<TARGET_OBJECTS:${target}>
      COMMENT "Listing the exports of ${target}'s own objects"
      VERBATIM
      COMMAND_EXPAND_LISTS
    )
    if(WIN32)
      target_link_options(${target} PRIVATE "${own}")
    else()
      target_link_options(${target} PRIVATE "LINKER:--version-script=${own}")
    endif()
  endif()
  if(WIN32)
    if(NOT FSIM_LIBRARY_OWN_EXPORTS)
      # Inline functions stay hidden: each DLL keeps its own copy regardless.
      target_link_options(${target} PRIVATE "LINKER:--export-all-symbols")
    endif()
  else()
    # Inline functions are shared too, so their static locals are unique.
    # Calls inside a library stay direct, and an unresolved symbol fails the
    # link as it does on Windows. The internal C++ ABI is not stable, so the
    # soname is the full version.
    set_target_properties(
      ${target}
      PROPERTIES
        VISIBILITY_INLINES_HIDDEN OFF
        VERSION "${PROJECT_VERSION}"
        SOVERSION "${PROJECT_VERSION}"
    )
    target_compile_options(${target} PRIVATE -fno-semantic-interposition)
    target_link_options(
      ${target}
      PRIVATE "LINKER:--no-undefined" "LINKER:-Bsymbolic-functions"
    )
  endif()
endfunction()

function(fsim_configure_executable target)
  target_compile_features(${target} PRIVATE cxx_std_20)
  target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/include")
  fsim_enable_warnings(${target})
  fsim_configure_debug_footprint(${target})
endfunction()

function(fsim_configure_command_entrypoint target)
  if(
    WIN32
    AND NOT MSVC
    AND NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
  )
    # GNU-compatible Windows CRTs select the wide-character startup object
    # explicitly; MSVC discovers wmain without an additional linker option.
    target_link_options(${target} PRIVATE -municode)
    # MSVC-like linkers generate their own manifest, so only GNU-compatible
    # links embed the long-path manifest as a resource.
    target_sources(${target} PRIVATE
      "${PROJECT_SOURCE_DIR}/src/platform/windows_long_paths.rc")
  endif()
  # Elaboration recurses on the main thread. Reserve the 8 MiB stack Linux
  # gives it instead of Windows' 1 MiB default.
  if(WIN32)
    if(MSVC OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
      target_link_options(${target} PRIVATE /STACK:8388608)
    else()
      target_link_options(${target} PRIVATE "LINKER:--stack,8388608")
    endif()
  endif()
endfunction()

function(fsim_configure_test_platform target)
  if(WIN32)
    if(
      MSVC
      OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
    )
      target_link_options(${target} PRIVATE /STACK:134217728)
    else()
      target_link_options(${target} PRIVATE "LINKER:--stack,134217728")
    endif()
    # Accumulated feature-matrix and API fixtures can exceed Windows' 1 MiB
    # default stack in both optimized and unoptimized Windows builds.
    # Reserve address space uniformly so newly split or merged test hosts do
    # not silently lose the protection carried by an older executable.
  endif()
endfunction()

set(FSIM_TEST_ASSERTIONS_HEADER
    "${PROJECT_BINARY_DIR}/generated/fsim_test_assertions.h")
file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/generated")
file(GENERATE
  OUTPUT "${FSIM_TEST_ASSERTIONS_HEADER}"
  CONTENT "#pragma once\n#undef NDEBUG\n")

function(fsim_configure_test target)
  fsim_configure_executable(${target})
  if(TARGET fsim_common_test_support)
    target_link_libraries(
      ${target} PRIVATE fsim_common_test_support)
  endif()
  # Tests call the elaborator, the parsers and the SystemC bridge (with the
  # Accellera runtime) directly; the application and the design model load
  # them on demand.
  if(TARGET fsim_elaborator)
    target_link_libraries(${target} PRIVATE fsim_elaborator)
    # The elaboration library gives the semantic library its constant
    # evaluator when it is loaded. Windows loads a library only for a symbol
    # the program names, so a test that calls the semantic library alone
    # names the elaborator's entry here.
    if(WIN32 AND NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
      target_link_options(
        ${target} PRIVATE "LINKER:-u,fsim_elaborator_entries_v1")
    endif()
  endif()
  if(TARGET fsim_systemc)
    target_link_libraries(
      ${target} PRIVATE fsim_systemc fsim_systemc_accellera_runtime)
  endif()
  if(TARGET fsim_parser)
    target_link_libraries(${target} PRIVATE fsim_parser)
  endif()
  # Several small, dependency-free tests intentionally use assert(). Keep
  # those assertions live in multi-config and Release test builds. A forced
  # header avoids the MSVC D9025 command-line warning produced by pairing
  # CMake's Release `/DNDEBUG` with a later `/UNDEBUG`.
  if(
    MSVC
    OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
  )
    target_compile_options(
      ${target} PRIVATE "/FI${FSIM_TEST_ASSERTIONS_HEADER}")
  else()
    target_compile_options(${target} PRIVATE -UNDEBUG)
  endif()
  fsim_configure_test_platform(${target})
endfunction()

# Keeps a copy of LIBRARY's file beside the first consumer for the consumers
# (all in one directory) that load it from there. The copy follows LIBRARY
# itself: a POST_BUILD step on a consumer runs only when that consumer
# relinks, so a change to LIBRARY alone left the old copy in place.
function(fsim_copy_library_beside library first_consumer)
  set(copy_target "${library}_beside_${first_consumer}")
  set(stamp "${CMAKE_CURRENT_BINARY_DIR}/${copy_target}.stamp")
  add_custom_command(
    OUTPUT "${stamp}"
    COMMAND
      "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${library}>"
      "$<TARGET_FILE_DIR:${first_consumer}>"
    COMMAND "${CMAKE_COMMAND}" -E touch "${stamp}"
    DEPENDS ${library}
    VERBATIM
  )
  add_custom_target(${copy_target} ALL DEPENDS "${stamp}")
  foreach(consumer IN ITEMS ${first_consumer} ${ARGN})
    add_dependencies(${consumer} ${copy_target})
  endforeach()
endfunction()

# Support, diagnostics, platform, project, object cache, and CLI parsing.
# fsim_base owns the one SQLite copy; other code uses its wrapper.
fsim_add_sqlite()
add_library(
  fsim_base ${FSIM_SUBSYSTEM_LIBRARY_TYPE}
  src/artifact/container.cpp
  src/cli/driver.cpp
  src/compiler/object_cache.cpp
  src/diagnostic/artifact_identity.cpp
  src/diagnostic/diagnostic.cpp
  src/platform/dynamic_library.cpp
  src/project/configuration.cpp
  src/project/project_language.cpp
  src/support/allocation_hooks.cpp
  src/support/environment.cpp
  src/support/host_cpu.cpp
  src/support/parallel_jobs.cpp
  src/support/payload_checksum.cpp
  src/support/sha256.cpp
  src/support/sqlite_database.cpp
  src/support/stack_growth.cpp
  src/support/interned_text.cpp
  src/support/symbol.cpp
  src/support/systemverilog_literal.cpp
  src/support/systemverilog_real_math.cpp
  src/support/teardown.cpp
  src/support/trace.cpp
  src/support/zero_pages.cpp
)
add_library(fsim::base ALIAS fsim_base)
fsim_configure_subsystem_library(fsim_base EXPORT_LIST)
target_link_libraries(fsim_base PRIVATE ${CMAKE_DL_LIBS} fsim_sqlite)
if(WIN32 AND FSIM_SUBSYSTEM_LIBRARY_TYPE STREQUAL "SHARED")
  # Windows binds operator new per module, so fsim_base supplies the one the
  # fsim DLLs use, which tests and profilers can redirect.
  target_compile_definitions(fsim_base PRIVATE FSIM_ALLOCATION_HOOKS=1)
  target_sources(fsim_base PRIVATE src/support/allocation_hooks.def)
endif()
# The libraries merged into fsim_base keep their names for consumers.
foreach(name IN ITEMS cli diagnostic object_cache platform project support)
  add_library(fsim_${name} INTERFACE)
  add_library(fsim::${name} ALIAS fsim_${name})
  target_link_libraries(fsim_${name} INTERFACE fsim_base)
endforeach()

# The compiler-owned VHDL subprogram signatures (IEEE 1076-2019 12.5): written
# at build time from the package declarations in third_party/ieee-1076-2019
# into the build tree.
find_program(FSIM_PYTHON_EXECUTABLE NAMES python3 python REQUIRED)
set(FSIM_INTRINSIC_SIGNATURES_SOURCE
  "${CMAKE_CURRENT_BINARY_DIR}/generated/vhdl_intrinsic_signatures.cpp")
set(FSIM_INTRINSIC_SIGNATURE_PACKAGES
  std/standard.vhdl std/textio.vhdl std/env.vhdl
  ieee/std_logic_1164.vhdl ieee/std_logic_textio.vhdl
  ieee/numeric_bit.vhdl ieee/numeric_bit_unsigned.vhdl
  ieee/numeric_std.vhdl ieee/numeric_std_unsigned.vhdl
  ieee/math_real.vhdl ieee/math_complex.vhdl)
list(TRANSFORM FSIM_INTRINSIC_SIGNATURE_PACKAGES PREPEND
  "${PROJECT_SOURCE_DIR}/third_party/ieee-1076-2019/")
add_custom_command(
  OUTPUT "${FSIM_INTRINSIC_SIGNATURES_SOURCE}"
  COMMAND "${FSIM_PYTHON_EXECUTABLE}" -I
    "${PROJECT_SOURCE_DIR}/scripts/generate_intrinsic_signatures.py"
    --root "${PROJECT_SOURCE_DIR}/third_party/ieee-1076-2019"
    --revisions "${PROJECT_SOURCE_DIR}/scripts/vhdl_intrinsic_revisions.tsv"
    --output "${FSIM_INTRINSIC_SIGNATURES_SOURCE}"
  DEPENDS
    "${PROJECT_SOURCE_DIR}/scripts/generate_intrinsic_signatures.py"
    "${PROJECT_SOURCE_DIR}/scripts/vhdl_intrinsic_revisions.tsv"
    ${FSIM_INTRINSIC_SIGNATURE_PACKAGES}
  COMMENT "Generating the compiler-owned VHDL subprogram signatures"
  VERBATIM
)

# The natively implemented declarations of the compiler-served VHDL packages
# of every supported edition (gate BD build D2, IEEE 1076-2019 16): written
# at build time from the edition source trees into the build tree. The
# standard library artifacts stamp their declarations from this table.
set(FSIM_NATIVE_INTRINSICS_SOURCE
  "${CMAKE_CURRENT_BINARY_DIR}/generated/vhdl_native_intrinsics.cpp")
set(FSIM_NATIVE_NAMES_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/include")
set(FSIM_NATIVE_NAMES_HEADER
  "${FSIM_NATIVE_NAMES_INCLUDE_DIR}/fsim/semantic/vhdl_native_names.hpp")
file(GLOB FSIM_NATIVE_INTRINSIC_PACKAGES CONFIGURE_DEPENDS
  "${PROJECT_SOURCE_DIR}/third_party/ieee-1076-2019/std/*.vhdl"
  "${PROJECT_SOURCE_DIR}/third_party/ieee-1076-2019/ieee/*.vhdl"
  "${PROJECT_SOURCE_DIR}/third_party/ieee-derived/*/std/*.vhdl"
  "${PROJECT_SOURCE_DIR}/third_party/ieee-derived/*/ieee/*.vhdl"
  "${PROJECT_SOURCE_DIR}/third_party/synopsys-derived/*/ieee/*.vhdl"
  "${PROJECT_SOURCE_DIR}/src/vhdl/vital/1995/*.vhdl"
  "${PROJECT_SOURCE_DIR}/src/vhdl/vital/2000/*.vhdl")
add_custom_command(
  OUTPUT "${FSIM_NATIVE_INTRINSICS_SOURCE}" "${FSIM_NATIVE_NAMES_HEADER}"
  COMMAND "${FSIM_PYTHON_EXECUTABLE}" -I
    "${PROJECT_SOURCE_DIR}/scripts/generate_vhdl_native_intrinsics.py"
    --root-2019 "${PROJECT_SOURCE_DIR}/third_party/ieee-1076-2019"
    --derived "${PROJECT_SOURCE_DIR}/third_party/ieee-derived"
    --synopsys-derived "${PROJECT_SOURCE_DIR}/third_party/synopsys-derived"
    --vital "${PROJECT_SOURCE_DIR}/src/vhdl/vital"
    --output "${FSIM_NATIVE_INTRINSICS_SOURCE}"
    --header "${FSIM_NATIVE_NAMES_HEADER}"
  DEPENDS
    "${PROJECT_SOURCE_DIR}/scripts/generate_vhdl_native_intrinsics.py"
    "${PROJECT_SOURCE_DIR}/scripts/derive_ieee_packages.py"
    ${FSIM_NATIVE_INTRINSIC_PACKAGES}
  COMMENT "Generating the native VHDL package intrinsic table"
  VERBATIM
)

add_library(fsim_semantic ${FSIM_SUBSYSTEM_LIBRARY_TYPE}
  src/semantic/compiled_design.cpp
  src/semantic/compiled_design_linker.cpp
  src/semantic/compiled_design_linker_classes.cpp
  src/semantic/compiled_design_normalization.cpp
  src/semantic/compiled_design_class_scope_ranges.cpp
  src/semantic/compiled_design_resolver.cpp
  src/semantic/compiled_design_vhdl_analysis.cpp
  src/semantic/compiled_design_vhdl_analysis_lookup.cpp
  src/semantic/compiled_design_vhdl_analysis_regions.cpp
  src/semantic/compiled_design_vhdl_analysis_stamp.cpp
  src/semantic/compiled_design_vhdl_analysis_walk.cpp
  src/semantic/compiled_design_vhdl_instantiation.cpp
  src/semantic/compiled_design_vhdl_object_subtype.cpp
  src/semantic/vhdl_component_binding.cpp
  src/semantic/vhdl_interface_package_map.cpp
  src/semantic/compiled_design_vhdl_range_direction.cpp
  src/semantic/compiled_design_vhdl_typing.cpp
  src/semantic/compiled_design_vhdl_typing_attributes.cpp
  src/semantic/compiled_design_vhdl_typing_operations.cpp
  src/semantic/compiled_design_vhdl_typing_types.cpp
  src/semantic/compiled_design_lookup_extended.cpp
  src/semantic/compiled_design_specialization.cpp
  src/semantic/compiled_design_specialization_vhdl_generate.cpp
  src/semantic/design_ir.cpp
  src/semantic/hierarchy_path.cpp
  src/semantic/model.cpp
  src/semantic/systemverilog_class_bindings.cpp
  src/semantic/systemverilog_class_constant_evaluator.cpp
  src/semantic/systemverilog_class_instance_actuals.cpp
  src/semantic/systemverilog_constant_name.cpp
  src/semantic/systemverilog_declarator.cpp
  src/semantic/systemverilog_enumeration_methods.cpp
  src/semantic/systemverilog_generated_class_identity.cpp
  src/semantic/systemverilog_saved_class_specializations.cpp
  src/semantic/systemverilog_class_specialization.cpp
  src/semantic/systemverilog_structure_image.cpp
  src/semantic/systemverilog_type_descriptor.cpp
  src/semantic/systemverilog_type_sign.cpp
  src/semantic/systemverilog_hir.cpp
  src/semantic/sva_plan.cpp
  src/semantic/vhdl_hir.cpp
  src/semantic/vhdl_index_subtype.cpp
  src/semantic/vhdl_numeric_relation.cpp
  src/semantic/vhdl_standard_catalog.cpp
  src/semantic/vhdl_standard_declaration.cpp
  src/semantic/vhdl_native_identity.cpp
  src/semantic/vhdl_native_intrinsic_stamp.cpp
  "${FSIM_INTRINSIC_SIGNATURES_SOURCE}"
  "${FSIM_NATIVE_INTRINSICS_SOURCE}"
  "${FSIM_NATIVE_NAMES_HEADER}"
  # The runtime parses run-time formats too (IEEE 1800-2017 21.3.3,
  # 21.3.4.3).
  src/frontend/input_format.cpp
  src/frontend/output_format.cpp)
add_library(fsim::semantic ALIAS fsim_semantic)
fsim_configure_subsystem_library(fsim_semantic EXPORT_LIST)
# Deep recursion continues on support::with_stack segments (fsim_base).
target_link_libraries(fsim_semantic PRIVATE fsim_base fsim_boost_pfr_headers)
# The generated native declaration enumerators (vhdl_native_names.hpp).
target_include_directories(fsim_semantic PUBLIC "${FSIM_NATIVE_NAMES_INCLUDE_DIR}")

# The design model of the front end (source names, coverage, SDF, scalar
# constants, package members): every command loads it.
set(
  FSIM_FRONTEND_SOURCES
  "${PROJECT_SOURCE_DIR}/src/frontend/common.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_cross_inventory.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_execution.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_limits.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_observation.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_options.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_persistence.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_percentage.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_point_identity.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_report.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_sampling.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_source_control.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_source_identity.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/sdf_lexer.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/sdf21_adapter.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/sdf30_adapter.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/sdf_construct_parser.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/sdf_ir.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/sdf_normalization.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/sdf_parser.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_preprocessor_support.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/systemverilog_scalar_folding.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/systemverilog_standard_package.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_udp.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/class_selection_support.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/parser_entries.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/systemverilog_package_members.cpp"
)
# The lexers, preprocessor, parsers and parse-time resolution: the design
# model loads them (src/frontend/parser_entries.cpp) when a command first
# reads source text.
set(
  FSIM_PARSER_SOURCES
  "${PROJECT_SOURCE_DIR}/src/frontend/parser_support.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/class_expression_resolution.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/class_expression_resolution_core.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/class_expression_resolution_calls.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/class_resolution.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/class_inheritance.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/uvm_roles.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_database_systemverilog.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_class_objects.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_instance_code.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/coverage_resolution.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/lexer.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/parser.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_preprocessor.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_annex.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_standard_support.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_core.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_core_part2.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_hierarchy.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_classes.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_assertions.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_assertion_formals.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_assertion_locals.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_assertion_resolution.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_assertion_resolution_support.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_sva.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_randsequence.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_interface_types.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_checker_resolution.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_coverage.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_coverage_bins.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_coverage_2023.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_dpi.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_declarations.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_types.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_switch.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_specify.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_strength.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_expressions.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_expressions_part2.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_functions.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_process_helpers.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_processes.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_udp.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_events.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_fork.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_units.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/verilog_parser_generate_names.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_conditional_analysis.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser_concurrent.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser_components.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser_core.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser_configurations.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser_declarations.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser_expressions.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser_functions.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser_packages.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser_psl.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_psl_analysis.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser_statements.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/vhdl_parser_support.cpp"
  "${PROJECT_SOURCE_DIR}/src/frontend/parser_entries_table.cpp"
)
add_library(
  fsim_frontend ${FSIM_SUBSYSTEM_LIBRARY_TYPE} ${FSIM_FRONTEND_SOURCES})
add_library(fsim::frontend ALIAS fsim_frontend)
fsim_configure_subsystem_library(fsim_frontend EXPORT_LIST)
target_link_libraries(
  fsim_frontend
  PUBLIC fsim_semantic fsim_base
  PRIVATE fsim_boost_pfr_headers
)

# The parsers, loaded from beside fsim_frontend on the first parse; tests
# link them.
add_library(fsim_parser ${FSIM_SUBSYSTEM_LIBRARY_TYPE} ${FSIM_PARSER_SOURCES})
add_library(fsim::parser ALIAS fsim_parser)
fsim_configure_subsystem_library(fsim_parser EXPORT_LIST)
target_link_libraries(fsim_parser PUBLIC fsim_frontend)
set_source_files_properties(
  src/frontend/parser_entries.cpp
  PROPERTIES COMPILE_DEFINITIONS
    "FSIM_PARSER_MODULE=\"$<TARGET_FILE_NAME:fsim_parser>\"")

add_library(
  fsim_runtime
  ${FSIM_SUBSYSTEM_LIBRARY_TYPE}
    src/runtime/code_coverage.cpp
    src/runtime/class_heap.cpp
    src/runtime/class_heap_save.cpp
    src/runtime/class_randomize.cpp
    src/runtime/class_containers.cpp
    src/runtime/class_methods.cpp
    src/runtime/class_static.cpp
    src/runtime/coverage_aggregation.cpp
    src/runtime/coverage_line_state.cpp
  src/runtime/native_plugin.cpp
  src/runtime/tf_argument.cpp
  src/runtime/tf_call.cpp
  src/runtime/tf_context.cpp
  src/runtime/tf_control.cpp
  src/runtime/tf_containment.cpp
  src/runtime/tf_instance.cpp
  src/runtime/tf_misc.cpp
  src/runtime/tf_plugin.cpp
  src/runtime/tf_registration.cpp
  src/runtime/tf_synchronization.cpp
  src/runtime/tf_time.cpp
  src/runtime/tf_value.cpp
  src/runtime/uvm_object.cpp
  src/runtime/uvm_object_copy.cpp
  src/runtime/uvm_object_policy.cpp
  src/runtime/uvm_packer.cpp
  src/runtime/uvm_synchronization.cpp
  src/runtime/uvm_test_runner.cpp
    src/runtime/uvm_component.cpp
    src/runtime/uvm_phase.cpp
    src/runtime/uvm_phase_quiescence.cpp
    src/runtime/uvm_activity.cpp
    src/runtime/uvm_callback.cpp
    src/runtime/uvm_register_model.cpp
    src/runtime/uvm_register_model_values.cpp
    src/runtime/uvm_register_model_maps.cpp
  src/runtime/uvm_register_model_frontdoor.cpp
  src/runtime/uvm_register_model_backdoor.cpp
  src/runtime/uvm_register_model_sequences.cpp
  src/runtime/uvm_register_model_coverage.cpp
    src/runtime/uvm_checkpoint.cpp
    src/runtime/run_state_archive.cpp
    src/runtime/run_state_image.cpp
    src/runtime/run_state_sections.cpp
    src/runtime/uvm_foreign.cpp
    src/runtime/uvm_foreign_integration.cpp
    src/runtime/uvm_objection.cpp
    src/runtime/uvm_tlm1.cpp
    src/runtime/uvm_tlm1_execution.cpp
    src/runtime/uvm_tlm1_analysis.cpp
    src/runtime/uvm_tlm2.cpp
  src/runtime/uvm_tlm2_transport.cpp
  src/runtime/uvm_transaction_policy.cpp
    src/runtime/uvm_sequence.cpp
    src/runtime/uvm_sequence_execution.cpp
    src/runtime/uvm_sequence_arbitration.cpp
    src/runtime/uvm_sequence_access.cpp
    src/runtime/uvm_sequence_macros.cpp
    src/runtime/uvm_sequence_handshake.cpp
    src/runtime/uvm_sequence_roles.cpp
    src/runtime/uvm_sequence_virtual.cpp
  src/runtime/uvm_registry.cpp
  src/runtime/uvm_factory.cpp
  src/runtime/uvm_resource.cpp
  src/runtime/uvm_config_db.cpp
  src/runtime/uvm_command_line.cpp
  src/runtime/uvm_report.cpp
  src/runtime/uvm_report_catcher.cpp
  src/runtime/uvm_report_handler.cpp
  src/runtime/uvm_report_server.cpp
    src/runtime/constraint_bounds.cpp
    src/runtime/constraint_expression.cpp
    src/runtime/constraint_solver.cpp
    src/runtime/foreign_call_process.cpp
  src/runtime/vhpi_composite.cpp
  src/runtime/vhpi_special.cpp
  src/runtime/vhpi_driver.cpp
  src/runtime/vhpi_write.cpp
  src/runtime/vhpi_time.cpp
  src/runtime/vhpi_callback.cpp
  src/runtime/vhpi_foreign.cpp
  src/runtime/vhpi_association.cpp
  src/runtime/vhpi_io.cpp
  src/runtime/vhpi_checkpoint.cpp
    src/runtime/vhpi_error.cpp
    src/runtime/vhpi_object.cpp
    src/runtime/vhpi_plugin.cpp
    src/runtime/vhpi_type.cpp
    src/runtime/vhpi_value.cpp
    src/runtime/vpi_plugin.cpp
    src/runtime/vpi_error.cpp
    src/runtime/vpi_object.cpp
    src/runtime/vpi_callback.cpp
    src/runtime/vpi_checkpoint.cpp
    src/runtime/vpi_type_descriptor.cpp
    src/runtime/vpi_control.cpp
    src/runtime/vpi_coverage.cpp
    src/runtime/vpi_io.cpp
    src/runtime/vpi_system.cpp
    src/runtime/vpi_value.cpp
    src/runtime/vpi_data_read.cpp
    src/runtime/vpi_value_control.cpp
    src/runtime/vpi_time.cpp
    src/runtime/packed_value.cpp
    src/runtime/scheduler.cpp
    src/runtime/scheduler_dispatch.cpp
    src/runtime/scheduler_events.cpp
    src/runtime/scheduler_systemverilog.cpp
    src/runtime/scheduler_generic_update.cpp
    src/runtime/vhdl_psl.cpp
    src/runtime/scope_randomize.cpp
    src/runtime/systemverilog_scalar.cpp
    src/runtime/systemverilog_scalar_text.cpp
    src/runtime/systemverilog_chandle.cpp
    src/runtime/systemverilog_string.cpp
    src/runtime/simir.cpp
    src/runtime/simir_sensitivity.cpp
    src/runtime/simir_region_graph.cpp
    src/runtime/simir_events.cpp
    src/runtime/simir_signal_driver_inventory.cpp
    src/runtime/simir_observation.cpp
    src/runtime/simir_process_execution_context.cpp
    src/runtime/simir_coverage.cpp
    src/runtime/simir_arithmetic.cpp
    src/runtime/simir_callable_context.cpp
    src/runtime/simir_container_algorithms.cpp
    src/runtime/simir_container_bridge.cpp
    src/runtime/simir_container_ops.cpp
    src/runtime/simir_containers.cpp
    src/runtime/simir_containers_part2.cpp
    src/runtime/simir_containers_shaped.cpp
    src/runtime/simir_container_values.cpp
    src/runtime/simir_execution.cpp
    src/runtime/simir_sva.cpp
    src/runtime/sva_engine.cpp
    src/runtime/sva_storage.cpp
    src/runtime/simir_execution_part2.cpp
    src/runtime/simir_fused_cone.cpp
    src/runtime/simir_static_kernel.cpp
    src/runtime/simir_static_kernel_analysis.cpp
    src/runtime/simir_static_kernel_behavioral.cpp
    src/runtime/simir_static_kernel_compiled.cpp
    src/runtime/simir_static_kernel_domains.cpp
    src/runtime/simir_static_kernel_edges.cpp
    src/runtime/simir_static_kernel_dynamic.cpp
    src/runtime/simir_static_kernel_execute.cpp
    src/runtime/simir_static_kernel_hosted.cpp
    src/runtime/simir_static_kernel_image.cpp
    src/runtime/simir_static_kernel_native_units.cpp
    src/runtime/simir_static_kernel_parallel.cpp
    src/runtime/simir_static_kernel_specialize.cpp
    src/runtime/simir_execution_context.cpp
    src/runtime/simir_execution_boundaries.cpp
    src/runtime/simir_execution_interpreter.cpp
    src/runtime/simir_execution_shared.cpp
    src/runtime/simir_sampled_values.cpp
    src/runtime/simir_file_binary.cpp
    src/runtime/simir_file_scanning.cpp
    src/runtime/simir_fork.cpp
    src/runtime/simir_files.cpp
    src/runtime/simir_format.cpp
    src/runtime/simir_interpreter.cpp
    src/runtime/simir_run_state_host.cpp
    src/runtime/simir_run_state_kernel.cpp
    src/runtime/simir_run_state_process.cpp
    src/runtime/simir_run_state_reset.cpp
    src/runtime/simir_foreign_net_delay.cpp
    src/runtime/simir_process_program.cpp
    src/runtime/simir_interpreter_profiles.cpp
    src/runtime/simir_logic.cpp
      src/runtime/simir_random_distribution.cpp
      src/runtime/simir_module_path.cpp
    src/runtime/simir_scheduling.cpp
    src/runtime/simir_scheduling_commit.cpp
    src/runtime/simir_scheduling_stage.cpp
    src/runtime/simir_synchronization.cpp
      src/runtime/simir_string_methods.cpp
      src/runtime/simir_vital.cpp
      src/runtime/simir_vital_memory_path.cpp
      src/runtime/simir_state.cpp
      src/runtime/fst_change_encoder.cpp
      src/runtime/fst_compression.cpp
      src/runtime/fst_reader.cpp
      src/runtime/fst_value_encoder.cpp
      src/runtime/fst_writer.cpp
    src/runtime/trace_model.cpp
    src/runtime/transaction_record.cpp
    src/runtime/vcd_writer.cpp
)
add_library(fsim::runtime ALIAS fsim_runtime)
fsim_configure_subsystem_library(fsim_runtime EXPORT_LIST)
target_link_libraries(fsim_runtime
  PUBLIC fsim_semantic fsim_tf
  PRIVATE fsim_boost_pfr_headers)
if(WIN32)
  target_link_libraries(fsim_runtime PUBLIC Advapi32)
endif()

  # The elaborated-design model and the VHDL analysis checks: every command
  # loads them. The elaborator (hierarchy builder, lowerer) is fsim_elaborator,
  # which the application loads when it elaborates.
  add_library(
    fsim_elaboration
    ${FSIM_SUBSYSTEM_LIBRARY_TYPE}
      src/elaboration/coverage_external_exclusions.cpp
      src/elaboration/coverage_hir_points.cpp
      src/elaboration/coverage_instance_identity.cpp
      src/elaboration/coverage_inventory.cpp
      src/elaboration/dpi_c_type.cpp
      src/elaboration/elaborated_design.cpp
      src/elaboration/elaborated_design_cone_fusion.cpp
      src/elaboration/elaborated_design_static_kernel.cpp
      src/elaboration/elaboration_constants.cpp
      src/elaboration/hierarchy_sv_array_pattern.cpp
      src/elaboration/hierarchy_sv_constant_evaluator.cpp
      src/elaboration/hierarchy_sv_constant_expression.cpp
      src/elaboration/hierarchy_sv_constant_operands.cpp
      src/elaboration/hierarchy_sv_constant_strings.cpp
      src/elaboration/hierarchy_sv_constant_enumerations.cpp
      src/elaboration/hierarchy_sv_constant_values.cpp
      src/elaboration/hierarchy_sv_constant_program.cpp
      src/elaboration/hierarchy_sv_semantic_constants.cpp
      src/elaboration/lowerer_driver_regions.cpp
      src/elaboration/operation_signal_remap.cpp
      src/elaboration/sdf_net_delay_dual_write.cpp
      src/elaboration/sdf_net_delay_split.cpp
      src/elaboration/vhdl_actual_values.cpp
      src/elaboration/vhdl_analysis_rules_choice.cpp
      src/elaboration/vhdl_analysis_rules_physical.cpp
      src/elaboration/vhdl_analysis_rules_subprogram.cpp
      src/elaboration/vhdl_environment_types.cpp
      src/elaboration/uvm_library_lookup.cpp
      src/elaboration/vhdl_hir_type_validation.cpp
  )
add_library(fsim::elaboration ALIAS fsim_elaboration)
fsim_configure_subsystem_library(fsim_elaboration EXPORT_LIST)
target_link_libraries(
  fsim_elaboration
  # The occurrence and declaration-storage tables in its public headers are
  # Boost.Unordered containers.
  PUBLIC fsim_frontend fsim_runtime fsim_boost_pfr_headers
  PRIVATE fsim_support
)

# The elaborator, loaded on demand by the application
# (src/app/application_elaborator_loader.cpp); tests link it.
add_library(
  fsim_elaborator
  ${FSIM_SUBSYSTEM_LIBRARY_TYPE}
    src/elaboration/elaborator_entries.cpp
    src/elaboration/coverage_exclusion_persistence.cpp
    src/elaboration/coverage_hir_fsm_hints.cpp
    src/elaboration/coverage_points.cpp
    src/elaboration/elaborate.cpp
    src/frontend/verilog_coverage_points.cpp
    src/frontend/vhdl_coverage_points.cpp
    src/elaboration/elaboration_vhdl_configuration_hir.cpp
    src/elaboration/elaboration_targets.cpp
    src/elaboration/hierarchy_packages.cpp
    src/elaboration/hierarchy_vhdl_associations.cpp
    src/elaboration/hierarchy_vhdl_instance_worklist.cpp
    src/elaboration/hierarchy_vhdl_processes.cpp
    src/elaboration/hierarchy_vhdl_resolution.cpp
    src/elaboration/vhdl_scalar_elements.cpp
    src/elaboration/vhdl_shaped_code.cpp
    src/elaboration/vhdl_string_bounds.cpp
    src/elaboration/hierarchy_vhdl_subprograms.cpp
    src/elaboration/hierarchy_builder.cpp
    src/elaboration/hir_id_spelling.cpp
    src/elaboration/persisted_callable_key.cpp
    src/elaboration/lowerer_body_cache.cpp
    src/elaboration/hierarchy_compiled_occurrence.cpp
    src/elaboration/hierarchy_coverage_monitors.cpp
    src/elaboration/hierarchy_resolution.cpp
    src/elaboration/hierarchy_specify.cpp
    src/elaboration/hierarchy_specify_expression.cpp
    src/elaboration/vital_wire_sources.cpp
    src/elaboration/hierarchy_sv_aliases.cpp
    src/elaboration/hierarchy_sv_configuration.cpp
    src/elaboration/hierarchy_sv_declarations.cpp
    src/elaboration/hierarchy_sv_generate.cpp
    src/elaboration/hierarchy_sv_instance_worklist.cpp
    src/elaboration/hierarchy_sv_interface_ports.cpp
    src/elaboration/hierarchy_sv_nettype.cpp
    src/elaboration/hierarchy_sv_parameters.cpp
    src/elaboration/hierarchy_sv_ports.cpp
    src/elaboration/hierarchy_sv_processes.cpp
    src/elaboration/hierarchy_sv_strings.cpp
    src/elaboration/hierarchy_sv_type_layout.cpp
    src/elaboration/hierarchy_systemc.cpp
    src/elaboration/delay_ticks.cpp
    src/elaboration/hierarchy_udp.cpp
    src/elaboration/virtual_interface_definition.cpp
    src/elaboration/lowerer_hir_capability.cpp
    src/elaboration/lowerer_hir_callable.cpp
    src/elaboration/lowerer_hir_callable_memo.cpp
    src/elaboration/lowerer_hir_shared_subprogram.cpp
    src/elaboration/lowerer_hir_container.cpp
    src/elaboration/lowerer_hir_coverage.cpp
  src/elaboration/lowerer_hir_coverage_fsm.cpp
    src/elaboration/lowerer_hir_value_path.cpp
    src/elaboration/lowerer_hir_vhdl_shape.cpp
    src/elaboration/lowerer_hir_expression.cpp
    src/elaboration/lowerer_hir_file.cpp
    src/elaboration/lowerer_hir_file_image.cpp
    src/elaboration/lowerer_hir_let.cpp
    src/elaboration/lowerer_hir_math.cpp
    src/elaboration/lowerer_hir_process.cpp
    src/elaboration/lowerer_sensitivity.cpp
    src/elaboration/lowerer_hir_statement.cpp
    src/elaboration/lowerer_hir_synchronization.cpp
    src/elaboration/hierarchy_vhdl_elaboration_evaluation.cpp
    src/elaboration/lowerer_hir_vhdl_access.cpp
    src/elaboration/lowerer_hir_vhdl_fixed.cpp
    src/elaboration/lowerer_hir_vhdl_float.cpp
    src/elaboration/lowerer_hir_vhdl_synopsys_misc.cpp
    src/elaboration/lowerer_hir_sv_resolution.cpp
    src/elaboration/lowerer_hir_sva.cpp
    src/elaboration/lowerer_hir_vhdl_shaped.cpp
    src/elaboration/lowerer_hir_vhdl_shaped_record.cpp
    src/elaboration/lowerer_hir_vhdl_shaped_result.cpp
    src/elaboration/lowerer_hir_vhdl_special.cpp
    src/elaboration/lowerer_hir_vhdl_vital.cpp
    src/elaboration/lowerer_hir_vhdl_vital_delay.cpp
    src/elaboration/lowerer_hir_vhdl_vital_memory.cpp
    src/elaboration/lowerer_hir_vhdl_vital_state.cpp
    src/elaboration/lowerer_hir_vhdl_vital_timing.cpp
    src/elaboration/vhdl_callable_legality.cpp
)
add_library(fsim::elaborator ALIAS fsim_elaborator)
fsim_configure_subsystem_library(fsim_elaborator EXPORT_LIST)
target_link_libraries(
  fsim_elaborator
  PUBLIC fsim_elaboration fsim_frontend fsim_runtime fsim_boost_pfr_headers
  PRIVATE fsim_support
)

# Artifact and library code is part of fsim_frontend, whose coverage
# database support calls it.
target_sources(
  fsim_frontend
  PRIVATE
  src/artifact/coverage_database.cpp
  src/artifact/coverage_database_codec.cpp
  src/artifact/coverage_exclusion_report.cpp
  src/artifact/coverage_report_model.cpp
  src/artifact/coverage_report_projection.cpp
  src/artifact/coverage_report_render.cpp
  src/artifact/coverage_report_render_html.cpp
  src/artifact/coverage_report_render_json.cpp
  src/artifact/coverage_report_render_support.cpp
  src/artifact/coverage_report_render_text.cpp
  src/artifact/coverage_database_merge.cpp
  src/artifact/coverage_database_model.cpp
  src/artifact/coverage_database_partial_merge.cpp
  src/artifact/coverage_identity.cpp
  src/artifact/design.cpp
  src/artifact/object.cpp
  src/library/artifact.cpp
)
add_library(fsim_library INTERFACE)
add_library(fsim::library ALIAS fsim_library)
target_link_libraries(fsim_library INTERFACE fsim_frontend)

target_link_libraries(
  fsim_runtime
  PUBLIC fsim_diagnostic
  PRIVATE fsim_boost_pfr_headers fsim_platform fsim_support
)

add_library(fsim_systemc_headers INTERFACE)
add_library(fsim::systemc_headers ALIAS fsim_systemc_headers)
target_compile_features(fsim_systemc_headers INTERFACE cxx_std_20)
target_include_directories(
  fsim_systemc_headers
  INTERFACE
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)

target_link_libraries(
  fsim_systemc_headers
  INTERFACE "${FSIM_SYSTEMC_INTERNAL_RUNTIME_TARGET}"
)

add_library(
  fsim_systemc_plugin_exports
  STATIC
    src/systemc/systemc_exports.cpp
)
add_library(
  fsim::systemc_plugin_exports
  ALIAS fsim_systemc_plugin_exports
)
fsim_configure_library(fsim_systemc_plugin_exports)
target_link_libraries(
  fsim_systemc_plugin_exports
  PUBLIC "${FSIM_SYSTEMC_INTERNAL_RUNTIME_TARGET}"
  PRIVATE scv fsim_systemc_accellera_runtime
)
target_link_libraries(
  fsim_systemc_headers
  INTERFACE fsim_systemc_plugin_exports
)

add_library(
  fsim_systemc
  ${FSIM_SUBSYSTEM_LIBRARY_TYPE}
    src/systemc/hierarchy.cpp
    src/systemc/hierarchy_callbacks.cpp
    src/systemc/systemc_entries.cpp
    src/systemc/incremental_artifact.cpp
    src/systemc/incremental_compiler.cpp
    src/systemc/kernel_backend_execution.cpp
    src/systemc/kernel_backend_protocol.cpp
    src/systemc/kernel_backend_session.cpp
    src/systemc/kernel_backend_synchronization.cpp
    src/systemc/kernel_backend_value_codec.cpp
    src/systemc/tlm1_backend.cpp
    src/systemc/tlm2_backend.cpp
    src/systemc/kernel_backend_inventory.cpp
    src/systemc/kernel_backend_binding_inventory.cpp
    src/systemc/kernel_backend_observation.cpp
    src/systemc/plugin_compiler.cpp
    src/systemc/plugin_compiler_common.cpp
    src/systemc/plugin_compiler_dependencies.cpp
    src/systemc/plugin_compiler_process.cpp
    src/systemc/plugin_loader.cpp
    src/systemc/scv_artifact.cpp
    src/systemc/scv_backend_protocol.cpp
    src/systemc/scv_constraints.cpp
    src/systemc/scv_extensions.cpp
    src/systemc/scv_random.cpp
    src/systemc/scv_recording.cpp
    src/systemc/scv_resources.cpp
    src/systemc/scv_smart_ptr.cpp
)
add_library(fsim::systemc ALIAS fsim_systemc)
fsim_configure_subsystem_library(fsim_systemc EXPORT_LIST)
if(WIN32)
  set(FSIM_SYSTEMC_INSTALLED_ACCELERA_LINK_LIBRARY
      "${CMAKE_INSTALL_FULL_LIBDIR}/${CMAKE_IMPORT_LIBRARY_PREFIX}fsim_systemc_accellera_runtime${CMAKE_IMPORT_LIBRARY_SUFFIX}")
else()
  set(FSIM_SYSTEMC_INSTALLED_ACCELERA_LINK_LIBRARY
      "${CMAKE_INSTALL_FULL_LIBDIR}/${CMAKE_SHARED_LIBRARY_PREFIX}fsim_systemc_accellera_runtime${CMAKE_SHARED_LIBRARY_SUFFIX}")
endif()
set(FSIM_SYSTEMC_INSTALLED_OFFICIAL_LINK_LIBRARY
    "${CMAKE_INSTALL_FULL_LIBDIR}/$<TARGET_LINKER_FILE_NAME:${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}>")
separate_arguments(
  FSIM_SYSTEMC_DEFAULT_COMPILE_OPTIONS
  NATIVE_COMMAND "${CMAKE_CXX_FLAGS}"
)
set(FSIM_SYSTEMC_DEFAULT_DEFINES)
set(FSIM_SYSTEMC_FILTERED_COMPILE_OPTIONS)
foreach(FSIM_SYSTEMC_DEFAULT_OPTION IN LISTS FSIM_SYSTEMC_DEFAULT_COMPILE_OPTIONS)
  if(FSIM_SYSTEMC_DEFAULT_OPTION MATCHES "^[-/]D(.+)$")
    list(APPEND FSIM_SYSTEMC_DEFAULT_DEFINES "${CMAKE_MATCH_1}")
  else()
    list(APPEND FSIM_SYSTEMC_FILTERED_COMPILE_OPTIONS
         "${FSIM_SYSTEMC_DEFAULT_OPTION}")
  endif()
endforeach()
if(WIN32)
  # Match the public definitions carried by the official shared SystemC
  # target even when a project names its compiler explicitly.
  list(APPEND FSIM_SYSTEMC_DEFAULT_DEFINES WIN32 SC_WIN_DLL)
endif()
list(REMOVE_DUPLICATES FSIM_SYSTEMC_DEFAULT_DEFINES)
list(
  JOIN FSIM_SYSTEMC_FILTERED_COMPILE_OPTIONS "|"
  FSIM_SYSTEMC_DEFAULT_COMPILE_OPTIONS_ENCODED
)
list(
  JOIN FSIM_SYSTEMC_DEFAULT_DEFINES "|"
  FSIM_SYSTEMC_DEFAULT_DEFINES_ENCODED
)
target_compile_definitions(
  fsim_systemc
  PRIVATE
    FSIM_BUILD_CONFIGURATION="$<CONFIG>"
    FSIM_SYSTEMC_INSTALLED_HEADER_PATH="${CMAKE_INSTALL_FULL_INCLUDEDIR}"
    FSIM_SYSTEMC_INSTALLED_UPSTREAM_HEADER_PATH="${CMAKE_INSTALL_FULL_INCLUDEDIR}"
    FSIM_INSTALLED_SCV_HEADER_PATH="${CMAKE_INSTALL_FULL_INCLUDEDIR}"
    FSIM_SYSTEMC_DEFAULT_COMPILER="${CMAKE_CXX_COMPILER}"
    FSIM_SYSTEMC_DEFAULT_COMPILE_OPTIONS="${FSIM_SYSTEMC_DEFAULT_COMPILE_OPTIONS_ENCODED}"
    FSIM_SYSTEMC_DEFAULT_DEFINES="${FSIM_SYSTEMC_DEFAULT_DEFINES_ENCODED}"
    FSIM_SYSTEMC_INSTALLED_PLUGIN_EXPORT_LIBRARY_PATH="${CMAKE_INSTALL_FULL_LIBDIR}/${CMAKE_STATIC_LIBRARY_PREFIX}fsim_systemc_plugin_exports${CMAKE_STATIC_LIBRARY_SUFFIX}"
    FSIM_SYSTEMC_INSTALLED_ACCELERA_LIBRARY_PATH="${FSIM_SYSTEMC_INSTALLED_ACCELERA_LINK_LIBRARY}"
    FSIM_SYSTEMC_INSTALLED_OFFICIAL_LIBRARY_PATH="${FSIM_SYSTEMC_INSTALLED_OFFICIAL_LINK_LIBRARY}"
    FSIM_INSTALLED_SCV_LIBRARY_PATH="${CMAKE_INSTALL_FULL_LIBDIR}/$<TARGET_LINKER_FILE_NAME:scv>"
    FSIM_SYSTEMC_RUNTIME_IDENTITY="${FSIM_SYSTEMC_RUNTIME_IDENTITY}"
)
# Paths into this checkout and its build tree go only to the sources that
# read them, so the other fsim_systemc sources compile the same in each
# checkout and share the compiler cache.
set_property(
  SOURCE src/systemc/incremental_compiler.cpp src/systemc/plugin_compiler.cpp
  APPEND PROPERTY COMPILE_DEFINITIONS
    FSIM_SYSTEMC_HEADER_PATH="${PROJECT_SOURCE_DIR}/include"
    FSIM_SYSTEMC_UPSTREAM_HEADER_PATH="${FSIM_SYSTEMC_OFFICIAL_SOURCE_DIR}/src"
    FSIM_SCV_HEADER_PATH="${FSIM_SCV_BUILD_SOURCE_DIR}/src"
    FSIM_SYSTEMC_PLUGIN_EXPORT_LIBRARY_PATH="$<TARGET_FILE:fsim_systemc_plugin_exports>"
    FSIM_SYSTEMC_ACCELERA_LIBRARY_PATH="$<TARGET_LINKER_FILE:fsim_systemc_accellera_runtime>"
    FSIM_SYSTEMC_OFFICIAL_LIBRARY_PATH="$<TARGET_LINKER_FILE:${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}>"
    FSIM_SCV_LIBRARY_PATH="$<TARGET_LINKER_FILE:scv>"
)
if(FSIM_WINDOWS_TOOLCHAIN_BUNDLE)
  # Installed plug-in builds default to the toolchain's compiler, which shares
  # bin with fsim.
  target_compile_definitions(
    fsim_systemc
    PRIVATE
      FSIM_SYSTEMC_BUNDLED_COMPILER="clang++.exe"
  )
endif()
target_link_libraries(
  fsim_systemc
  PRIVATE fsim_systemc_accellera_runtime
  PUBLIC
    fsim_platform
    fsim_systemc_headers
    fsim_project
    fsim_diagnostic
    fsim_object_cache
    fsim_runtime
    fsim_semantic
    scv
)
if(WIN32)
  # The bridge is loaded on demand with the safe DLL search (its own
  # directory and the system's, never PATH; dynamic_library.cpp), and the
  # upstream SystemC runtime DLL is built into its own directory, so the
  # build tree keeps a copy beside the bridge as installation does
  # (fsim_install_windows_runtime).
  fsim_copy_library_beside(
    "${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}" fsim_systemc)
endif()
add_library(fsim_api SHARED src/api/api.cpp src/api/api_session.cpp)
add_library(fsim::api ALIAS fsim_api)
fsim_configure_library(fsim_api)
target_link_libraries(fsim_api PRIVATE fsim_project fsim_diagnostic)
target_compile_definitions(
  fsim_api
  PRIVATE FSIM_SHARED FSIM_BUILDING_LIBRARY
  INTERFACE FSIM_SHARED
)
set_target_properties(
  fsim_api
  PROPERTIES
    EXPORT_NAME api
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)
if(UNIX AND NOT APPLE)
  target_link_options(
    fsim_api
    PRIVATE
      "LINKER:--version-script=${PROJECT_SOURCE_DIR}/cmake/fsim_api.map"
  )
  set_property(
    TARGET fsim_api
    APPEND
    PROPERTY LINK_DEPENDS "${PROJECT_SOURCE_DIR}/cmake/fsim_api.map"
  )
endif()

if(FSIM_WITH_LLVM)
  # The native code generator (and LLVM) is a module loaded on first use
  # (src/compiler/static_kernel_codegen_loader.cpp), beside the subsystem
  # libraries.
  add_library(
    fsim_compiler
    MODULE
      src/compiler/static_kernel_codegen.cpp
      src/compiler/static_kernel_sva_automaton.cpp
      src/compiler/static_kernel_sva_symbols.cpp
  )
  add_library(fsim::compiler ALIAS fsim_compiler)
  fsim_configure_subsystem_library(fsim_compiler EXPORT_LIST OWN_EXPORTS)
  # The LLVM layer was once fsim_llvm (the per-process JIT, since removed);
  # consumers may keep that name. It now carries the v4 kernel code generator.
  add_library(fsim_llvm INTERFACE)
  add_library(fsim::llvm ALIAS fsim_llvm)
  target_link_libraries(fsim_compiler PUBLIC fsim_runtime fsim_base
    PRIVATE fsim_boost_pfr_headers)
  target_include_directories(fsim_compiler SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
  target_compile_definitions(
    fsim_compiler
    PRIVATE FSIM_BUILD_CONFIGURATION="$<CONFIG>"
    PUBLIC FSIM_HAS_LLVM=1
  )
  if(MSVC)
    # LLVM's DenseMap templates trigger C4702 in MSVC after instantiation,
    # even when their headers are marked external.
    target_compile_options(fsim_compiler PRIVATE /wd4702)
  endif()

  # Prefer the component libraries when the LLVM package provides them
  # (TC1, Q-C2-8: the code generator module links only the components it
  # uses: module load 52.0 -> 19.7 MB RSS on Linux; Windows uses the
  # toolchain's llvm-static package). A distribution's monolithic imported
  # target serves otherwise. Consumers of the old fsim_llvm name call LLVM
  # themselves and linked it through that static library, so the name keeps
  # carrying LLVM.
  if(TARGET LLVMCore AND TARGET LLVMOrcJIT AND TARGET LLVMPasses)
    set(FSIM_LLVM_COMPONENTS ON)
  else()
    set(FSIM_LLVM_COMPONENTS OFF)
  endif()
  if(TARGET LLVM AND NOT FSIM_LLVM_COMPONENTS)
    target_link_libraries(fsim_compiler PRIVATE LLVM)
    target_link_libraries(fsim_llvm INTERFACE LLVM)
    get_target_property(FSIM_LLVM_TYPE LLVM TYPE)
    if(WIN32 AND FSIM_LLVM_TYPE STREQUAL "SHARED_LIBRARY")
      # Windows loads the generator module with the safe DLL search (its
      # own directory and the system's, never PATH; dynamic_library.cpp),
      # so its LLVM DLL sits beside it in the build tree as it does
      # installed (fsim_install_windows_runtime).
      add_custom_command(
        TARGET fsim_compiler
        POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
          "$<TARGET_FILE:LLVM>" "$<TARGET_FILE_DIR:fsim_compiler>"
        VERBATIM
      )
    endif()
  else()
    llvm_map_components_to_libnames(
      FSIM_LLVM_LIBRARIES
      core
      executionengine
      native
      nativecodegen
      object
      orcjit
      passes
      runtimedyld
      support
      targetparser
    )
    target_link_libraries(fsim_compiler PRIVATE ${FSIM_LLVM_LIBRARIES})
    target_link_libraries(fsim_llvm INTERFACE ${FSIM_LLVM_LIBRARIES})
    # The static components stay the module's own on every platform: its
    # exports are its own objects' symbols (OWN_EXPORTS above), so no other
    # LLVM in the process binds to them. Unused sections go.
    if(NOT APPLE)
      target_link_options(fsim_compiler PRIVATE "LINKER:--gc-sections")
    endif()
    message(STATUS "fsim LLVM backend: static LLVM components")
  endif()
endif()

if(EXISTS "${PROJECT_SOURCE_DIR}/src/app/application.cpp")
  # The application is four layers: HIR lowering and artifact codecs;
  # simulation, tracing, coverage and SDF; sessions, phases and workspaces;
  # and the Tcl console with the CLI composition root.
  add_library(
    fsim_lowering
    ${FSIM_SUBSYSTEM_LIBRARY_TYPE}
      src/app/application.cpp
      src/app/application_analysis.cpp
      src/app/application_systemc_bridge.cpp
      src/app/application_compiled_environment.cpp
      src/app/application_compiled_environment_sv.cpp
      src/app/application_compiled_environment_vhdl.cpp
      src/app/application_compiled_design.cpp
      src/app/application_path_resolution.cpp
      src/app/application_standard_library.cpp
      src/app/application_standard_library_artifact.cpp
      src/app/application_vhdl_analysis.cpp
      src/app/application_design_ir.cpp
      src/app/application_design_artifact_codec.cpp
      src/app/application_hierarchy_path_codec.cpp
      src/app/application_runtime_path_codec.cpp
      src/app/application_design_artifact_hir_codec.cpp
      src/app/application_standard_package.cpp
      src/app/application_semantic.cpp
      src/app/application_constraint_lowering.cpp
      src/app/application_systemverilog_class_hir.cpp
      src/app/application_systemverilog_hir.cpp
      src/app/application_systemverilog_hir_projection.cpp
      src/app/application_functional_coverage.cpp
      src/app/application_systemverilog_coverage_hir.cpp
      src/app/application_systemverilog_executable_hir.cpp
      src/app/application_vhdl_hir.cpp
      src/app/application_vhdl_hir_builder.cpp
      src/app/application_vhdl_hir_projection.cpp
      src/app/application_vhdl_hir_callables.cpp
      src/app/application_vhdl_hir_statements.cpp
      src/app/application_vhdl_hir_types.cpp
      src/app/application_vhdl_mode_view.cpp
      src/app/application_vhdl_psl.cpp
      src/app/application_vhdl_executable_hir.cpp
  )
  add_library(
    fsim_simulation
    ${FSIM_SUBSYSTEM_LIBRARY_TYPE}
      src/app/application_sdf_annotation_scope.cpp
      src/app/application_sdf_cell_resolution.cpp
      src/app/application_sdf_endpoint_resolution.cpp
      src/app/application_sdf_mapping_validation.cpp
      src/app/application_sdf_value_policy.cpp
      src/app/application_sdf_target_plan.cpp
      src/app/application_sdf_vital_target_plan.cpp
      src/app/application_sdf_vital_path_timing.cpp
      src/app/application_sdf_vital_models.cpp
      src/app/application_sdf_vital_precedence.cpp
      src/runtime/sdf_vital_scheduling.cpp
      src/runtime/sdf_vital_timing_checks.cpp
      src/app/application_sdf_vital_reannotation.cpp
      src/app/application_sdf_path_timing.cpp
      src/app/application_sdf_interconnect_timing.cpp
      src/app/application_sdf_mixed_verilog.cpp
      src/app/application_sdf_mixed_systemverilog.cpp
      src/app/application_sdf_mixed_systemc.cpp
      src/app/application_sdf_mixed_resolution.cpp
      src/app/application_sdf_foreign_interfaces.cpp
      src/app/application_sdf_vital_observability.cpp
      src/app/application_sdf_vital_archive.cpp
      src/app/application_sdf_vital_phases.cpp
      src/app/application_sdf_delay_modes.cpp
      src/app/application_sdf_primary_timing_checks.cpp
      src/app/application_sdf_secondary_timing_checks.cpp
      src/app/application_sdf_condition_timing.cpp
      src/app/application_sdf_pulse_timing.cpp
      src/app/application_sdf_precedence.cpp
      src/app/application_sdf_reannotation.cpp
      src/app/application_sdf_control.cpp
      src/app/application_sdf_session.cpp
      src/app/application_sdf_vital_generics.cpp
      src/app/application_sdf_effective_archive.cpp
      src/app/application_sdf_observability.cpp
      src/runtime/sdf_scheduling.cpp
      src/runtime/sdf_drive_timing.cpp
      src/app/application_sdf_schema.cpp
      src/app/application_sdf_artifact_identity.cpp
      src/app/application_sdf_portable_archive.cpp
      src/app/application_sdf_phase_persistence.cpp
      src/app/application_coverage_command.cpp
      src/app/application_coverage_database_psl.cpp
      src/app/application_coverage_control.cpp
      src/app/application_debug_coverage.cpp
      src/app/application_uvm_inspection.cpp
      src/app/application_trace_archive.cpp
      src/app/application_trace_api.cpp
      src/app/application_trace_format.cpp
      src/app/application_trace_control.cpp
      src/app/application_trace_hierarchy.cpp
      src/app/application_trace_observation.cpp
      src/app/application_scv_trace.cpp
      src/app/application_run.cpp
      src/app/application_class_randomization.cpp
      src/app/application_class_execution.cpp
      src/app/application_class_method_lookup.cpp
      src/app/application_vhdl_debug.cpp
      src/app/application_vpi.cpp
      src/app/application_foreign_run_state.cpp
    src/app/application_foreign_signal.cpp
      src/app/application_vpi_class_model.cpp
      src/app/application_vpi_foreign.cpp
      src/app/application_vpi_frames.cpp
      src/app/application_vpi_statements.cpp
      src/app/application_vhpi_foreign.cpp
      src/app/application_dpi_foreign.cpp
      src/app/application_class_inspection.cpp
      src/app/application_simulation.cpp
      src/app/application_simulation_accessors.cpp
      src/app/application_simulation_impl_core.cpp
      src/app/application_simulation_impl_coverage.cpp
      src/app/application_simulation_impl_save.cpp
      src/app/application_simulation_impl_scope.cpp
      src/app/application_simulation_impl_setup.cpp
      src/app/application_simulation_impl_setup_execution.cpp
      src/app/application_simulation_impl_source.cpp
      src/app/application_simulation_impl_uvm.cpp
      src/app/application_simulation_scalar.cpp
      src/app/application_uvm_registry.cpp
      src/app/application_uvm_command_line.cpp
      src/app/application_uvm_report_methods.cpp
      src/app/application_time.cpp
      src/app/application_tf.cpp
      src/app/application_acc_scheduler.cpp
      src/app/application_tf_scheduler.cpp
  )
  add_library(
    fsim_application
    ${FSIM_SUBSYSTEM_LIBRARY_TYPE}
      src/app/application_workspace.cpp
      src/app/application_workspace_catalogs.cpp
      src/app/application_workspace_compile.cpp
      src/app/application_elaborator.cpp
      src/app/application_workspace_objects.cpp
      src/app/application_standard_library_load.cpp
      src/app/application_workspace_selection.cpp
      src/app/application_workspace_store.cpp
      src/app/application_workspace_store_io.cpp
      src/app/application_workspace_store_catalog.cpp
      src/app/application_workspace_store_transaction.cpp
      src/app/application_workspace_store_snapshot.cpp
      src/app/application_workspace_systemc.cpp
      src/app/application_build.cpp
      src/app/application_lowered_body_store.cpp
      src/app/application_check.cpp
      src/app/application_debug_control.cpp
      src/app/application_debugger.cpp
      src/app/application_library_export.cpp
      src/app/application_library_import.cpp
      src/app/application_phase_compile.cpp
      src/app/application_phase_design.cpp
      src/app/application_phase_object.cpp
      src/app/application_run_commands.cpp
  )
  # make_cli_services, the CLI composition root, binds the Tcl console, so it
  # lives in fsim_tcl. Without Tcl there is no fsim_tcl: the root and tcl.cpp's
  # "Tcl unavailable" handler join fsim_application. FSIM_CLI_LIBRARY names
  # the library that provides the root.
  if(FSIM_WITH_TCL)
    add_library(
      fsim_tcl
      ${FSIM_SUBSYSTEM_LIBRARY_TYPE}
        src/app/application_services.cpp
        src/app/tcl.cpp
        src/app/tcl_commands.cpp
        src/app/tcl_command_catalog.cpp
        src/app/tcl_config_commands.cpp
        src/app/tcl_references.cpp
        src/app/tcl_workspace_commands.cpp
        src/app/tcl_object_commands.cpp
        src/app/tcl_debugger_commands.cpp
        src/app/tcl_completion.cpp
        src/app/tcl_completion_adapter.cpp
        src/app/tcl_console.cpp
        src/app/tcl_transcript.cpp
    )
    add_library(fsim::tcl ALIAS fsim_tcl)
    fsim_configure_subsystem_library(fsim_tcl EXPORT_LIST)
    target_link_libraries(fsim_tcl PUBLIC fsim_application)
    set(FSIM_CLI_LIBRARY fsim_tcl)
  else()
    target_sources(
      fsim_application
      PRIVATE
        src/app/application_services.cpp
        src/app/tcl.cpp
    )
    set(FSIM_CLI_LIBRARY fsim_application)
  endif()
  if(FSIM_ENABLE_ALLOCATION_PROFILING)
    target_sources(fsim_application PRIVATE src/app/allocation_profile.cpp)
    target_compile_definitions(
      fsim_application PRIVATE FSIM_ENABLE_ALLOCATION_PROFILING=1)
  endif()
  add_library(fsim::lowering ALIAS fsim_lowering)
  add_library(fsim::simulation ALIAS fsim_simulation)
  add_library(fsim::application ALIAS fsim_application)
  foreach(target IN ITEMS fsim_lowering fsim_simulation fsim_application)
    fsim_configure_subsystem_library(${target} EXPORT_LIST)
  endforeach()
  file(
    RELATIVE_PATH
    FSIM_IEEE_LIBRARY_RELATIVE_TO_BINDIR
    "${CMAKE_INSTALL_FULL_BINDIR}"
    "${CMAKE_INSTALL_FULL_DATADIR}/fsim/vhdl/ieee-1076-2019"
  )
  file(
    TO_CMAKE_PATH
    "${FSIM_IEEE_LIBRARY_RELATIVE_TO_BINDIR}"
    FSIM_IEEE_LIBRARY_RELATIVE_TO_BINDIR
  )
  target_compile_definitions(
    fsim_lowering
    PRIVATE
      "FSIM_IEEE_LIBRARY_RELATIVE_TO_BINDIR=\"${FSIM_IEEE_LIBRARY_RELATIVE_TO_BINDIR}\""
  )
  # The checkout's path goes only to the source that reads it, so the other
  # fsim_lowering sources compile the same in each checkout and share the
  # compiler cache.
  set_property(
    SOURCE src/app/application_standard_library.cpp
    APPEND PROPERTY COMPILE_DEFINITIONS
      "FSIM_IEEE_LIBRARY_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}/third_party/ieee-1076-2019\""
  )
  # Precompiled VHDL standard libraries (gate BD build D2, IEEE 1076-2019
  # 16): managed libraries STD and IEEE per edition, compiled from the
  # edition's source tree at build time by fsim_standard_library_builder and
  # mapped into every workspace. The key of an edition covers its IEEE tree,
  # its Synopsys tree (third_party/synopsys-derived/1987 for 1987..2002, /2008
  # for 2008 and 2019) and src/vhdl/vital (fsim's clean-room VITAL
  # declarations): the SHA-256 of the three
  # SHA256SUMS digests, recorded at configure time.
  file(READ "${PROJECT_SOURCE_DIR}/include/fsim/version.hpp" FSIM_VERSION_HEADER)
  string(REGEX MATCH
    "standard_library_cache_version =[ \t\r\n]*\"([^\"]+)\""
    FSIM_STDLIB_VERSION_MATCH "${FSIM_VERSION_HEADER}")
  if(NOT CMAKE_MATCH_1)
    message(FATAL_ERROR "include/fsim/version.hpp lacks standard_library_cache_version")
  endif()
  set(FSIM_STANDARD_LIBRARY_CACHE_VERSION "${CMAKE_MATCH_1}")
  set(FSIM_STANDARD_LIBRARY_BUILD_DIR
    "${PROJECT_BINARY_DIR}/share/fsim/lib/${FSIM_STANDARD_LIBRARY_CACHE_VERSION}")
  set(FSIM_STANDARD_LIBRARY_KEYS_DIR "${PROJECT_BINARY_DIR}/generated/stdlib")
  set(FSIM_STANDARD_LIBRARY_KEYS "")
  foreach(edition IN ITEMS 1987 1993 2000 2002 2008 2019)
    if(edition STREQUAL "2019")
      set(tree "${PROJECT_SOURCE_DIR}/third_party/ieee-1076-2019")
    elseif(edition STREQUAL "2000")
      set(tree "${PROJECT_SOURCE_DIR}/third_party/ieee-derived/2002")
    else()
      set(tree "${PROJECT_SOURCE_DIR}/third_party/ieee-derived/${edition}")
    endif()
    if(edition STREQUAL "2008" OR edition STREQUAL "2019")
      set(synopsys_tree "${PROJECT_SOURCE_DIR}/third_party/synopsys-derived/2008")
    else()
      set(synopsys_tree "${PROJECT_SOURCE_DIR}/third_party/synopsys-derived/1987")
    endif()
    set(vital_tree "${PROJECT_SOURCE_DIR}/src/vhdl/vital")
    set(sums_combined "")
    set(sums_files "")
    foreach(sums_tree IN ITEMS "${tree}" "${synopsys_tree}" "${vital_tree}")
      file(SHA256 "${sums_tree}/SHA256SUMS" tree_sums_digest)
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sums_tree}/SHA256SUMS")
      string(APPEND sums_combined "${sums_tree}:${tree_sums_digest}\n")
      list(APPEND sums_files "${sums_tree}/SHA256SUMS")
    endforeach()
    # Tree paths enter the digest relative to the source root, so the key
    # does not depend on where the checkout lives.
    string(REPLACE "${PROJECT_SOURCE_DIR}/" "" sums_combined "${sums_combined}")
    string(SHA256 sums_digest "${sums_combined}")
    string(APPEND FSIM_STANDARD_LIBRARY_KEYS
      "FSIM_VHDL_STDLIB_SOURCES(Vhdl${edition}, \"${sums_digest}\")\n")
    set(FSIM_STANDARD_LIBRARY_TREE_${edition} "${tree}")
    set(FSIM_STANDARD_LIBRARY_SUMS_${edition} ${sums_files})
    set(FSIM_STANDARD_LIBRARY_EXTRA_TREES_${edition} "${synopsys_tree}" "${vital_tree}")
  endforeach()
  file(CONFIGURE OUTPUT "${FSIM_STANDARD_LIBRARY_KEYS_DIR}/vhdl_standard_library_keys.inc"
    CONTENT "${FSIM_STANDARD_LIBRARY_KEYS}" @ONLY)
  # Precompiled UVM libraries (gate BD build D2b): the key of each release is
  # the SHA-256 of third_party/uvm-<release>/SHA256SUMS; empty when the build
  # has no UVM sources (FSIM_UVM_SOURCE_MODE=OFF), so the runtime reports the
  # library as unavailable (FSIM-UVM-LIBRARY-002).
  set(FSIM_UVM_LIBRARY_KEYS "")
  foreach(uvm_entry IN ITEMS
      "uvm_1_2|1.2|${FSIM_UVM_1_2_SOURCE_DIR}"
      "ieee_1800_2_2020_3_1|2020.3.1|${FSIM_UVM_2020_3_1_SOURCE_DIR}")
    string(REPLACE "|" ";" uvm_entry "${uvm_entry}")
    list(GET uvm_entry 0 uvm_enumerator)
    list(GET uvm_entry 1 uvm_release)
    list(GET uvm_entry 2 uvm_source_dir)
    set(uvm_sums_digest "")
    if(NOT uvm_source_dir STREQUAL "")
      set(uvm_sums "${PROJECT_SOURCE_DIR}/third_party/uvm-${uvm_release}/SHA256SUMS")
      file(SHA256 "${uvm_sums}" uvm_sums_digest)
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${uvm_sums}")
    endif()
    string(APPEND FSIM_UVM_LIBRARY_KEYS
      "FSIM_UVM_LIBRARY_SOURCES(${uvm_enumerator}, \"${uvm_sums_digest}\")\n")
  endforeach()
  file(CONFIGURE OUTPUT "${FSIM_STANDARD_LIBRARY_KEYS_DIR}/uvm_library_keys.inc"
    CONTENT "${FSIM_UVM_LIBRARY_KEYS}" @ONLY)
  set_property(
    SOURCE src/app/application_standard_library_artifact.cpp
    APPEND PROPERTY COMPILE_DEFINITIONS
      "FSIM_STANDARD_LIBRARY_BUILD_DIR=\"${FSIM_STANDARD_LIBRARY_BUILD_DIR}\""
  )
  set_property(
    SOURCE src/app/application_standard_library_artifact.cpp
    APPEND PROPERTY INCLUDE_DIRECTORIES "${FSIM_STANDARD_LIBRARY_KEYS_DIR}"
  )
  target_link_libraries(
    fsim_lowering
    PUBLIC
      fsim_base
      fsim_elaboration
      fsim_frontend
    PRIVATE
      fsim_boost_pfr_headers
  )
  # The SystemC bridge is loaded from beside fsim_lowering when a command
  # first touches SystemC (application_systemc_bridge.cpp).
  set_source_files_properties(
    src/app/application_systemc_bridge.cpp
    PROPERTIES COMPILE_DEFINITIONS
      "FSIM_SYSTEMC_MODULE=\"$<TARGET_FILE_NAME:fsim_systemc>\"")
  add_dependencies(fsim_lowering fsim_systemc)
  target_link_libraries(
    fsim_simulation
    PUBLIC fsim_lowering
    PRIVATE fsim_boost_pfr_headers
  )
  # DPI-C imports call foreign functions through libffi.
  if(TARGET libffi)
    target_link_libraries(fsim_simulation PRIVATE libffi)
    set_source_files_properties(
      src/app/application_dpi_foreign.cpp
      PROPERTIES COMPILE_DEFINITIONS FSIM_HAS_LIBFFI=1)
  endif()
  target_link_libraries(
    fsim_application
    PUBLIC fsim_simulation
  )
  # The elaborator is loaded from beside fsim_application when a command
  # elaborates (application_elaborator.cpp).
  set_source_files_properties(
    src/app/application_elaborator.cpp
    PROPERTIES COMPILE_DEFINITIONS
      "FSIM_ELABORATOR_MODULE=\"$<TARGET_FILE_NAME:fsim_elaborator>\"")
  add_dependencies(fsim_application fsim_elaborator fsim_parser)
  if(FSIM_WITH_LLVM)
    # FSIM_HAS_LLVM changes the layout of types every application layer
    # shares, so it is PUBLIC on the lowest one.
    target_compile_definitions(fsim_lowering PUBLIC FSIM_HAS_LLVM=1)
    # The generator module is loaded from beside fsim_simulation.
    target_sources(fsim_simulation PRIVATE
      src/compiler/cached_object_linker.cpp
      src/compiler/static_kernel_codegen_loader.cpp)
    set_source_files_properties(
      src/compiler/static_kernel_codegen_loader.cpp
      PROPERTIES COMPILE_DEFINITIONS
        "FSIM_STATIC_KERNEL_CODEGEN_MODULE=\"$<TARGET_FILE_NAME:fsim_compiler>\"")
    add_dependencies(fsim_simulation fsim_compiler)
  endif()
  if(FSIM_WITH_TCL)
    add_library(fsim_isocline STATIC third_party/isocline/src/isocline.c)
    target_compile_features(fsim_isocline PRIVATE c_std_99)
    set_target_properties(fsim_isocline PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(MSVC)
      target_compile_options(fsim_isocline PRIVATE /W0)
    else()
      target_compile_options(fsim_isocline PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion -Wshadow
        -Wno-unused-function -Wno-conversion -Wno-shadow)
      if(FSIM_WARNINGS_AS_ERRORS)
        target_compile_options(fsim_isocline PRIVATE -Werror)
      endif()
    endif()
    target_include_directories(
      fsim_isocline
      PUBLIC "${PROJECT_SOURCE_DIR}/third_party/isocline/include"
      PRIVATE "${PROJECT_SOURCE_DIR}/third_party/isocline/src")
    target_link_libraries(fsim_tcl PRIVATE fsim_isocline fsim_tcl_dependency)
    target_compile_definitions(fsim_tcl PUBLIC FSIM_HAS_TCL=1)
    if(FSIM_WITH_BUNDLED_TCL)
      # The script library is built in, so fsim and applications that embed
      # it need no Tcl files on disk; FSIM_TCL_LIBRARY still overrides it.
      set(FSIM_EMBEDDED_TCL_SOURCE
        "${CMAKE_CURRENT_BINARY_DIR}/generated/fsim_embedded_tcl_library.cpp")
      add_custom_command(
        OUTPUT "${FSIM_EMBEDDED_TCL_SOURCE}"
        COMMAND
          "${CMAKE_COMMAND}"
          "-DTCL_INSTALL_DIR=${FSIM_FETCHED_TCL_INSTALL_DIR}"
          "-DTCL_LIBRARY_VERSION=${FSIM_TCL_LIBRARY_VERSION}"
          "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/generated/embedded-tcl"
          "-DOUTPUT=${FSIM_EMBEDDED_TCL_SOURCE}"
          -P "${PROJECT_SOURCE_DIR}/cmake/EmbedTclLibrary.cmake"
        DEPENDS
          "${FSIM_FETCHED_TCL_STATIC_LIBRARY}"
          "${PROJECT_SOURCE_DIR}/cmake/EmbedTclLibrary.cmake"
        COMMENT "Embedding the Tcl script library"
        VERBATIM
      )
      target_sources(fsim_tcl PRIVATE "${FSIM_EMBEDDED_TCL_SOURCE}")
      target_compile_definitions(
        fsim_tcl
        PRIVATE
          "FSIM_EMBEDDED_TCL_LIBRARY=\"tcl${FSIM_TCL_LIBRARY_VERSION}\""
      )
    endif()
  endif()
  # The configuration scripts a snapshot opens with run in the CLI library.
  target_link_libraries(fsim_api PRIVATE ${FSIM_CLI_LIBRARY})
endif()

# The builder of the precompiled VHDL standard libraries, and the libraries
# themselves (one workspace directory per edition): built with every build,
# before fsim.
add_executable(fsim_standard_library_builder
  src/tools/fsim_standard_library_builder.cpp)
fsim_configure_executable(fsim_standard_library_builder)
target_include_directories(fsim_standard_library_builder
  PRIVATE "${PROJECT_SOURCE_DIR}/src/app")
target_link_libraries(fsim_standard_library_builder PRIVATE fsim_application)
# The builder runs during the build. On Windows the loader finds DLLs beside
# the executable and on PATH only, and the upstream SystemC runtime DLL is
# built into its own directory, so that directory joins PATH for the run.
set(FSIM_STANDARD_LIBRARY_BUILDER_LAUNCH "")
if(WIN32)
  set(FSIM_STANDARD_LIBRARY_BUILDER_LAUNCH
    "${CMAKE_COMMAND}" -E env --modify
    "PATH=path_list_prepend:$<TARGET_FILE_DIR:${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}>"
    --)
endif()
set(FSIM_STANDARD_LIBRARY_ARTIFACTS "")
foreach(edition IN ITEMS 1987 1993 2000 2002 2008 2019)
  set(tree "${FSIM_STANDARD_LIBRARY_TREE_${edition}}")
  file(GLOB tree_sources CONFIGURE_DEPENDS "${tree}/std/*.vhdl" "${tree}/ieee/*.vhdl")
  foreach(extra_tree IN LISTS FSIM_STANDARD_LIBRARY_EXTRA_TREES_${edition})
    file(GLOB extra_sources CONFIGURE_DEPENDS
      "${extra_tree}/ieee/*.vhdl" "${extra_tree}/1995/*.vhdl"
      "${extra_tree}/2000/*.vhdl")
    list(APPEND tree_sources ${extra_sources})
  endforeach()
  set(edition_directory "${FSIM_STANDARD_LIBRARY_BUILD_DIR}/vhdl-${edition}")
  set(artifact "${edition_directory}/standard-library.key")
  add_custom_command(
    OUTPUT "${artifact}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${edition_directory}"
    COMMAND ${FSIM_STANDARD_LIBRARY_BUILDER_LAUNCH}
      "$<TARGET_FILE:fsim_standard_library_builder>"
      --edition ${edition}
      --source-root "${PROJECT_SOURCE_DIR}"
      --output "${edition_directory}"
    DEPENDS fsim_standard_library_builder ${FSIM_STANDARD_LIBRARY_SUMS_${edition}}
      ${tree_sources}
    COMMENT "Compiling the VHDL-${edition} standard libraries STD and IEEE"
    VERBATIM
  )
  list(APPEND FSIM_STANDARD_LIBRARY_ARTIFACTS "${artifact}")
endforeach()
# The precompiled UVM libraries (gate BD build D2b, library `uvm` per
# release): one command per release whose kit is configured. Compiling a kit
# peaks near 2.5 GB, so the commands are chained and never run together.
set(FSIM_UVM_LIBRARY_PREVIOUS "")
foreach(uvm_entry IN ITEMS
    "1.2|${FSIM_UVM_1_2_SOURCE_DIR}"
    "2020.3.1|${FSIM_UVM_2020_3_1_SOURCE_DIR}")
  string(REPLACE "|" ";" uvm_entry "${uvm_entry}")
  list(GET uvm_entry 0 uvm_release)
  list(GET uvm_entry 1 uvm_source_dir)
  if(uvm_source_dir STREQUAL "")
    continue()
  endif()
  file(GLOB_RECURSE uvm_kit_sources CONFIGURE_DEPENDS "${uvm_source_dir}/src/*")
  set(uvm_directory
    "${FSIM_STANDARD_LIBRARY_BUILD_DIR}/systemverilog/uvm-${uvm_release}")
  set(artifact "${uvm_directory}/standard-library.key")
  add_custom_command(
    OUTPUT "${artifact}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${uvm_directory}"
    COMMAND ${FSIM_STANDARD_LIBRARY_BUILDER_LAUNCH}
      "$<TARGET_FILE:fsim_standard_library_builder>"
      --uvm-release uvm-${uvm_release}
      --source-root "${uvm_source_dir}"
      --output "${uvm_directory}"
    DEPENDS fsim_standard_library_builder
      "${PROJECT_SOURCE_DIR}/third_party/uvm-${uvm_release}/SHA256SUMS"
      ${uvm_kit_sources} ${FSIM_UVM_LIBRARY_PREVIOUS}
    COMMENT "Compiling the precompiled UVM ${uvm_release} library"
    VERBATIM
  )
  list(APPEND FSIM_STANDARD_LIBRARY_ARTIFACTS "${artifact}")
  set(FSIM_UVM_LIBRARY_PREVIOUS "${artifact}")
endforeach()
add_custom_target(fsim_standard_libraries ALL
  DEPENDS ${FSIM_STANDARD_LIBRARY_ARTIFACTS})
install(
  DIRECTORY "${PROJECT_BINARY_DIR}/share/fsim/lib/"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fsim/lib"
)

if(EXISTS "${PROJECT_SOURCE_DIR}/src/main.cpp")
  add_executable(fsim src/main.cpp)
  add_dependencies(fsim fsim_standard_libraries)
  fsim_configure_executable(fsim)
  fsim_configure_command_entrypoint(fsim)
  fsim_use_mimalloc(fsim)
  if(DEFINED FSIM_CLI_LIBRARY)
    target_link_libraries(fsim PRIVATE ${FSIM_CLI_LIBRARY})
  else()
    target_link_libraries(fsim PRIVATE fsim_cli)
  endif()
  if(FSIM_ENABLE_ALLOCATION_PROFILING)
    target_compile_definitions(fsim_base PRIVATE FSIM_ENABLE_ALLOCATION_PROFILING=1)
    target_sources(fsim PRIVATE src/app/allocation_profile_global_new.cpp)
  endif()
  # The cocotb integration (fsim cocotb makefile|pythonpath) beside the
  # build-tree executable, laid out as it is installed.
  set(FSIM_COCOTB_FILES
    Makefile.fsim
    fsim_cocotb/__init__.py
    fsim_cocotb/runner.py)
  set(FSIM_COCOTB_OUTPUTS)
  foreach(FSIM_COCOTB_FILE IN LISTS FSIM_COCOTB_FILES)
    if(FSIM_COCOTB_FILE STREQUAL "Makefile.fsim")
      set(FSIM_COCOTB_OUTPUT
        "${PROJECT_BINARY_DIR}/share/fsim/cocotb/${FSIM_COCOTB_FILE}")
    else()
      set(FSIM_COCOTB_OUTPUT
        "${PROJECT_BINARY_DIR}/share/fsim/cocotb/python/${FSIM_COCOTB_FILE}")
    endif()
    add_custom_command(
      OUTPUT "${FSIM_COCOTB_OUTPUT}"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${PROJECT_SOURCE_DIR}/src/cocotb/${FSIM_COCOTB_FILE}"
        "${FSIM_COCOTB_OUTPUT}"
      DEPENDS "${PROJECT_SOURCE_DIR}/src/cocotb/${FSIM_COCOTB_FILE}"
      VERBATIM)
    list(APPEND FSIM_COCOTB_OUTPUTS "${FSIM_COCOTB_OUTPUT}")
  endforeach()
  add_custom_target(fsim_cocotb_files DEPENDS ${FSIM_COCOTB_OUTPUTS})
  add_dependencies(fsim fsim_cocotb_files)
endif()

set(FSIM_SYSTEMC_RUNTIME_TARGET_MANIFEST
    "${CMAKE_BINARY_DIR}/systemc-accellera-targets.txt")

if(FSIM_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(FSIM_BUILD_FUZZERS)
  add_subdirectory(tests/fuzz)
endif()

fsim_systemc_write_runtime_target_manifest(
  "${FSIM_SYSTEMC_RUNTIME_TARGET_MANIFEST}")

install(
  FILES
    include/svdpi.h
    include/vpi_user.h
    include/sv_vpi_user.h
    include/vhpi_user.h
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)
install(
  FILES
    include/fsim/api.h
    include/fsim/systemc.hpp
    include/fsim/systemc_abi.h
    include/fsim/version.hpp
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/fsim"
)
install(
  FILES
    include/fsim/runtime/native_plugin_abi.h
    include/fsim/runtime/tf_plugin_abi.h
    include/fsim/runtime/veriuser.h
    include/fsim/runtime/acc_user.h
    include/fsim/runtime/vpi_abi.h
    include/fsim/runtime/vpi_bridge.h
    include/fsim/runtime/vhpi_bridge.h
    include/fsim/runtime/simir_driver_inventory.hpp
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/fsim/runtime"
)
# The installed C++ surface is what SystemC models compile against: the
# Accellera bridge (and SCV's scv.hpp, installed with SCV). fsim's own C++
# interfaces (SystemC/SCV backends, workspace compilation, plug-in loading,
# project, diagnostics, semantic model) are not installed (owner 2026-12-08):
# the shipped libraries export only what fsim's binaries call, so their
# functions could not be linked (fsim.installed-public-contract checks every
# out-of-line C++ function an installed header declares is exported).
install(
  FILES include/fsim/systemc/accellera.hpp
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/fsim/systemc"
)
if(TARGET fsim)
  install(
    TARGETS fsim
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
  )
endif()
if(FSIM_WITH_BUNDLED_TCL)
  # The Tcl script library is built into fsim (zipfs), so it is not installed.
  install(
    FILES "${FSIM_FETCHED_TCL_LICENSE_FILE}"
    DESTINATION "${CMAKE_INSTALL_DOCDIR}/third-party"
    RENAME "tcl-license.terms"
  )
endif()
if(FSIM_WITH_BUNDLED_LIBFFI)
  install(
    FILES "${FSIM_BUNDLED_LIBFFI_LICENSE_FILE}"
    DESTINATION "${CMAKE_INSTALL_DOCDIR}/third-party"
    RENAME "libffi-license.txt"
  )
endif()
if(FSIM_WITH_TCL)
  install(
    FILES
      third_party/isocline/LICENSE
      third_party/isocline/PROVENANCE.md
    DESTINATION "${CMAKE_INSTALL_DOCDIR}/third-party/isocline"
  )
endif()
install(
  TARGETS fsim_tf
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
install(
  TARGETS fsim_api
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
# Shipped copies of the EXPORT_LIST libraries. Every target that compiles
# sources is listed with its objects in export-lists/objects.tsv, as "ship"
# (installed binaries, plug-in SDK libraries, third-party code) or "test"
# (targets under tests/). A library's shipped copy links its own objects
# with an export file that names what the "ship" targets call in it.
function(fsim_collect_compiled_targets directory out)
  get_property(targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
  set(found)
  foreach(target IN LISTS targets)
    get_target_property(type ${target} TYPE)
    if(type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY|STATIC_LIBRARY|OBJECT_LIBRARY)$")
      list(APPEND found ${target})
    endif()
  endforeach()
  get_property(subdirectories DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
  foreach(subdirectory IN LISTS subdirectories)
    fsim_collect_compiled_targets("${subdirectory}" nested)
    list(APPEND found ${nested})
  endforeach()
  set(${out} ${found} PARENT_SCOPE)
endfunction()

get_property(FSIM_EXPORT_LIST_LIBRARIES GLOBAL PROPERTY FSIM_EXPORT_LIST_LIBRARIES)
if(FSIM_EXPORT_LIST_LIBRARIES)
  set(FSIM_EXPORT_LIST_OBJECTS "${PROJECT_BINARY_DIR}/export-lists/objects.tsv")
  fsim_collect_compiled_targets("${PROJECT_SOURCE_DIR}" FSIM_COMPILED_TARGETS)
  set(FSIM_EXPORT_LIST_OBJECT_LINES)
  set(FSIM_SHIPPED_CONSUMERS)
  foreach(target IN LISTS FSIM_COMPILED_TARGETS)
    get_target_property(source_dir ${target} SOURCE_DIR)
    file(RELATIVE_PATH relative "${PROJECT_SOURCE_DIR}" "${source_dir}")
    if(relative MATCHES "^tests(/|$)")
      set(kind test)
    else()
      set(kind ship)
      get_target_property(excluded ${target} EXCLUDE_FROM_ALL)
      get_property(directory_excluded DIRECTORY "${source_dir}"
        PROPERTY EXCLUDE_FROM_ALL)
      if(NOT excluded AND NOT directory_excluded)
        list(APPEND FSIM_SHIPPED_CONSUMERS ${target})
      endif()
    endif()
    string(APPEND FSIM_EXPORT_LIST_OBJECT_LINES
      "${target}\t${kind}\t$<JOIN:$<TARGET_OBJECTS:${target}>,\n${target}\t${kind}\t>\n")
  endforeach()
  file(GENERATE OUTPUT "${FSIM_EXPORT_LIST_OBJECTS}"
    CONTENT "${FSIM_EXPORT_LIST_OBJECT_LINES}")

  foreach(library IN LISTS FSIM_EXPORT_LIST_LIBRARIES)
    set(shipped ${library}_shipped)
    if(WIN32)
      set(exports "${PROJECT_BINARY_DIR}/export-lists/${library}.def")
      set(format def)
    else()
      set(exports "${PROJECT_BINARY_DIR}/export-lists/${library}.map")
      set(format elf)
    endif()
    set(consumers ${FSIM_SHIPPED_CONSUMERS})
    list(REMOVE_ITEM consumers ${library})
    add_custom_command(
      OUTPUT "${exports}"
      COMMAND "${FSIM_PYTHON_EXECUTABLE}" -I
        "${PROJECT_SOURCE_DIR}/scripts/fsim_export_list.py"
        --nm "${CMAKE_NM}" --objects "${FSIM_EXPORT_LIST_OBJECTS}"
        --library ${library} --format ${format} --output "${exports}"
      DEPENDS
        "${PROJECT_SOURCE_DIR}/scripts/fsim_export_list.py"
        "${FSIM_EXPORT_LIST_OBJECTS}" ${library} ${consumers}
      COMMENT "Computing the exports of the shipped ${library}"
      VERBATIM
    )
    add_custom_target(${shipped}_exports DEPENDS "${exports}")
    # A module (loaded by path, beside the library that loads it) stays a
    # module: shipped/ holds every library a shipped run loads.
    get_target_property(library_type ${library} TYPE)
    if(library_type STREQUAL "MODULE_LIBRARY")
      add_library(${shipped} MODULE $<TARGET_OBJECTS:${library}>)
    else()
      add_library(${shipped} SHARED $<TARGET_OBJECTS:${library}>)
    endif()
    add_dependencies(${shipped} ${shipped}_exports)
    target_link_libraries(${shipped}
      PRIVATE $<TARGET_PROPERTY:${library},LINK_LIBRARIES>)
    get_target_property(options ${library} LINK_OPTIONS)
    if(options)
      # The build tree's own-objects list (OWN_EXPORTS) gives way to the
      # shipped copy's own export file.
      list(FILTER options EXCLUDE REGEX "-own\\.(def|map)$")
      target_link_options(${shipped} PRIVATE ${options})
    endif()
    if(WIN32)
      target_link_options(${shipped} PRIVATE "${exports}")
    else()
      target_link_options(${shipped} PRIVATE
        "LINKER:--version-script=${exports}")
    endif()
    if(NOT WIN32 AND NOT library_type STREQUAL "MODULE_LIBRARY")
      set_target_properties(${shipped} PROPERTIES
        VERSION "${PROJECT_VERSION}" SOVERSION "${PROJECT_VERSION}")
    endif()
    set_target_properties(${shipped} PROPERTIES
      OUTPUT_NAME ${library}
      LINKER_LANGUAGE CXX
      LINK_DEPENDS "${exports}"
      LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/shipped"
      RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/shipped"
      ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/shipped")
    get_target_property(install_rpath ${library} INSTALL_RPATH)
    if(install_rpath)
      set_target_properties(${shipped} PROPERTIES INSTALL_RPATH "${install_rpath}")
    endif()
  endforeach()
  if(WIN32 AND TARGET fsim_compiler_shipped AND FSIM_LLVM_TYPE STREQUAL "SHARED_LIBRARY")
    # The shipped generator module loads as the build tree's does.
    add_custom_command(
      TARGET fsim_compiler_shipped
      POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:LLVM>" "$<TARGET_FILE_DIR:fsim_compiler_shipped>"
      VERBATIM
    )
  endif()
  if(WIN32 AND TARGET fsim_systemc_shipped)
    # The shipped bridge loads as the build tree's does.
    fsim_copy_library_beside(
      "${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}" fsim_systemc_shipped)
  endif()
  if(FSIM_BUILD_TESTS)
    # The shipped copies must serve every shipped binary (CI: fsim on them).
    add_test(
      NAME fsim.shipped-libraries
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_SHIPPED_DIR=${PROJECT_BINARY_DIR}/shipped"
        "-DFSIM_OUTPUT_DIR=${PROJECT_BINARY_DIR}/tests/shipped-libraries"
        -P "${PROJECT_SOURCE_DIR}/cmake/RunShippedLibrariesSmoke.cmake")
    set_tests_properties(fsim.shipped-libraries PROPERTIES
      LABELS "fast;install;packaging" TIMEOUT 600)
  endif()
endif()

if(FSIM_SUBSYSTEM_LIBRARY_TYPE STREQUAL "SHARED")
  # Subsystem libraries are runtime dependencies only: their import libraries
  # and development symlinks are not a public link surface.
  set(FSIM_SUBSYSTEM_TARGETS
    fsim_base fsim_semantic fsim_frontend fsim_parser fsim_runtime
    fsim_elaboration fsim_elaborator
    fsim_systemc)
  foreach(target IN ITEMS
      fsim_lowering fsim_simulation fsim_application fsim_tcl)
    if(TARGET ${target})
      list(APPEND FSIM_SUBSYSTEM_TARGETS ${target})
    endif()
  endforeach()
  # A library with an export list is installed as its shipped copy.
  foreach(library IN LISTS FSIM_EXPORT_LIST_LIBRARIES)
    list(TRANSFORM FSIM_SUBSYSTEM_TARGETS REPLACE "^${library}$" "${library}_shipped")
  endforeach()
  install(
    TARGETS ${FSIM_SUBSYSTEM_TARGETS}
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" NAMELINK_SKIP
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" EXCLUDE_FROM_ALL
  )
  if(TARGET fsim_compiler)
    # A module is a LIBRARY artifact on every platform; it is installed
    # beside fsim_simulation, which loads it from its own directory.
    if(WIN32)
      set(FSIM_COMPILER_MODULE_DESTINATION "${CMAKE_INSTALL_BINDIR}")
    else()
      set(FSIM_COMPILER_MODULE_DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    endif()
    set(FSIM_COMPILER_INSTALLED fsim_compiler)
    if(TARGET fsim_compiler_shipped)
      set(FSIM_COMPILER_INSTALLED fsim_compiler_shipped)
    endif()
    install(
      TARGETS ${FSIM_COMPILER_INSTALLED}
      LIBRARY DESTINATION "${FSIM_COMPILER_MODULE_DESTINATION}"
    )
  endif()
endif()
install(
  TARGETS
    fsim_systemc_plugin_exports
    fsim_systemc_accellera_runtime
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
fsim_install_windows_runtime()
configure_package_config_file(
  "${PROJECT_SOURCE_DIR}/cmake/fsimConfig.cmake.in"
  "${PROJECT_BINARY_DIR}/fsimConfig.cmake"
  INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/fsim"
)
write_basic_package_version_file(
  "${PROJECT_BINARY_DIR}/fsimConfigVersion.cmake"
  VERSION "${PROJECT_VERSION}"
  COMPATIBILITY SameMajorVersion
)
configure_file(
  "${PROJECT_SOURCE_DIR}/cmake/fsim.pc.in"
  "${PROJECT_BINARY_DIR}/fsim.pc"
  @ONLY
)
install(
  FILES
    "${PROJECT_BINARY_DIR}/fsimConfig.cmake"
    "${PROJECT_BINARY_DIR}/fsimConfigVersion.cmake"
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/fsim"
)
install(
  FILES "${PROJECT_BINARY_DIR}/fsim.pc"
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig"
)
install(
  FILES LICENSE README.md
  DESTINATION "${CMAKE_INSTALL_DOCDIR}"
)
install(
  DIRECTORY docs/
  DESTINATION "${CMAKE_INSTALL_DOCDIR}"
  FILES_MATCHING PATTERN "*.md"
)
install(
  DIRECTORY third_party/ieee-1076-2019/
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fsim/vhdl/ieee-1076-2019"
)
install(
  DIRECTORY third_party/ieee-derived/
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fsim/vhdl/ieee-derived"
)
install(
  FILES scripts/vhdl_ieee_removals.tsv scripts/vhdl_ieee_rewrites.tsv
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fsim/vhdl/ieee-derived"
)
install(
  DIRECTORY third_party/synopsys-ieee/
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fsim/vhdl/synopsys-ieee"
)
install(
  DIRECTORY third_party/synopsys-derived/
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fsim/vhdl/synopsys-derived"
)
install(
  FILES third_party/synopsys-ieee/NOTICE
  DESTINATION "${CMAKE_INSTALL_DOCDIR}/third-party/synopsys-ieee"
)
install(
  DIRECTORY third_party/uvm-1.2/kit/
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fsim/uvm/uvm-1.2"
)
install(
  DIRECTORY third_party/uvm-2020.3.1/kit/
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fsim/uvm/uvm-2020.3.1"
)
install(
  FILES
    third_party/uvm-1.2/README.md
    third_party/uvm-1.2/SHA256SUMS
    third_party/uvm-1.2/kit/LICENSE.txt
    third_party/uvm-1.2/kit/NOTICE.txt
  DESTINATION "${CMAKE_INSTALL_DOCDIR}/third-party/uvm-1.2"
)
install(
  FILES
    third_party/uvm-2020.3.1/README.md
    third_party/uvm-2020.3.1/SHA256SUMS
    third_party/uvm-2020.3.1/kit/LICENSE.txt
    third_party/uvm-2020.3.1/kit/NOTICE.txt
  DESTINATION "${CMAKE_INSTALL_DOCDIR}/third-party/uvm-2020.3.1"
)
install(
  FILES
    third_party/systemc-3.0.2/SOURCE_MANIFEST.txt
    third_party/systemc-3.0.2/systemc-3.0.2.spdx.json
  DESTINATION "${CMAKE_INSTALL_DOCDIR}/third-party/systemc-3.0.2"
)
install(
  FILES
    third_party/scv-2.0.1/PATCHES.txt
    third_party/scv-2.0.1/SOURCE_MANIFEST.txt
    third_party/scv-2.0.1/scv-2.0.1.spdx.json
  DESTINATION "${CMAKE_INSTALL_DOCDIR}/third-party/scv-2.0.1"
)
install(
  FILES src/cocotb/Makefile.fsim
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fsim/cocotb"
)
install(
  FILES src/cocotb/fsim_cocotb/__init__.py src/cocotb/fsim_cocotb/runner.py
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fsim/cocotb/python/fsim_cocotb"
)
install(
  DIRECTORY examples/
  DESTINATION "${CMAKE_INSTALL_DATADIR}/fsim/examples"
  PATTERN ".fsim-cache" EXCLUDE
  PATTERN ".fsim" EXCLUDE
  PATTERN "*.dll" EXCLUDE
  PATTERN "*.dylib" EXCLUDE
  PATTERN "*.fst" EXCLUDE
  PATTERN "*.o" EXCLUDE
  PATTERN "*.obj" EXCLUDE
  PATTERN "*.so" EXCLUDE
  PATTERN "*.vcd" EXCLUDE
)
