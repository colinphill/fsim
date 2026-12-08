# SPDX-License-Identifier: Apache-2.0
# Runs the fsim executable on the shipped copies of the export-listed
# libraries (FSIM_SHIPPED_DIR, searched before the build tree's libraries):
# a function a shipped binary calls but the copy does not export fails here
# rather than in an installed fsim. On ELF every symbol binds at load.

cmake_minimum_required(VERSION 3.25)

foreach(FSIM_REQUIRED IN ITEMS
    FSIM_EXECUTABLE FSIM_SHIPPED_DIR FSIM_OUTPUT_DIR)
  if(NOT DEFINED ${FSIM_REQUIRED} OR "${${FSIM_REQUIRED}}" STREQUAL "")
    message(FATAL_ERROR "${FSIM_REQUIRED} is required")
  endif()
endforeach()

file(REMOVE_RECURSE "${FSIM_OUTPUT_DIR}")
file(MAKE_DIRECTORY
  "${FSIM_OUTPUT_DIR}/vhdl" "${FSIM_OUTPUT_DIR}/sv" "${FSIM_OUTPUT_DIR}/systemc")

if(CMAKE_HOST_WIN32)
  set(ENV{PATH} "${FSIM_SHIPPED_DIR};$ENV{PATH}")
else()
  set(ENV{LD_LIBRARY_PATH} "${FSIM_SHIPPED_DIR}:$ENV{LD_LIBRARY_PATH}")
  set(ENV{LD_BIND_NOW} 1)
endif()

file(WRITE "${FSIM_OUTPUT_DIR}/vhdl/shipped_vhdl.vhd" [=[
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity shipped_vhdl is end entity;
architecture a of shipped_vhdl is
  signal clk : std_logic := '0';
  signal count : unsigned(7 downto 0) := (others => '0');
begin
  clk <= not clk after 5 ns when now < 200 ns;
  process (clk) begin
    if rising_edge(clk) then count <= count + 1; end if;
  end process;
  process begin
    wait for 201 ns;
    report "shipped vhdl count=" & integer'image(to_integer(count));
    wait;
  end process;
end architecture;
]=])
file(WRITE "${FSIM_OUTPUT_DIR}/sv/shipped_sv.sv" [=[
module shipped_sv;
  logic clk = 0;
  int count = 0;
  always #5 clk = ~clk;
  always_ff @(posedge clk) count <= count + 1;
  initial begin
    #201 $display("shipped sv count=%0d", count);
    $finish;
  end
endmodule
]=])

file(WRITE "${FSIM_OUTPUT_DIR}/systemc/shipped_sc.cpp" [=[
#include <systemc>
#include <fsim/systemc/accellera.hpp>

#include <cstdio>

SC_MODULE(ShippedTop) {
    SC_CTOR(ShippedTop) { SC_METHOD(hello); }
    void hello() {
        std::printf("shipped systemc hello\n");
        std::fflush(stdout);
    }
};

SC_FSIM_EXPORT_AS(ShippedTop, "shipped_top");
]=])

function(fsim_shipped_run directory expected)
  execute_process(
    COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${FSIM_OUTPUT_DIR}/${directory}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR
      "fsim ${ARGN} on the shipped libraries failed (${result}):\n${output}")
  endif()
  if(NOT expected STREQUAL "" AND NOT output MATCHES "${expected}")
    message(FATAL_ERROR
      "fsim ${ARGN} on the shipped libraries printed no '${expected}':\n${output}")
  endif()
  set_property(GLOBAL APPEND_STRING PROPERTY FSIM_SHIPPED_OUTPUT "${output}")
  set_property(GLOBAL APPEND_STRING
    PROPERTY "FSIM_SHIPPED_OUTPUT_${directory}" "${output}")
endfunction()

# The loader names every object it initializes, by path, at start-up and on
# demand (the elaborator and the native code generator are loaded beside the
# library that loads them).
set(FSIM_SHIPPED_LOADER_TRACE OFF)
if(CMAKE_HOST_UNIX AND NOT CMAKE_HOST_APPLE)
  set(FSIM_SHIPPED_LOADER_TRACE ON)
  set(ENV{LD_DEBUG} libs)
endif()
fsim_shipped_run(vhdl "" --version)
fsim_shipped_run(vhdl "" compile -q --standard 2008 shipped_vhdl.vhd)
fsim_shipped_run(vhdl "" elaborate -q work.shipped_vhdl)
fsim_shipped_run(vhdl "shipped vhdl count=20" simulate)
fsim_shipped_run(sv "" compile -q shipped_sv.sv)
fsim_shipped_run(sv "" elaborate -q work.shipped_sv)
fsim_shipped_run(sv "shipped sv count=20" simulate)
fsim_shipped_run(systemc "" systemc compile shipped_sc.cpp)
fsim_shipped_run(systemc "" systemc link)
fsim_shipped_run(systemc "" elaborate -q work.shipped_top)
fsim_shipped_run(systemc "shipped systemc hello" simulate)
unset(ENV{LD_DEBUG})

if(FSIM_SHIPPED_LOADER_TRACE)
  get_property(trace GLOBAL PROPERTY FSIM_SHIPPED_OUTPUT)
  get_filename_component(shipped "${FSIM_SHIPPED_DIR}" REALPATH)
  file(GLOB FSIM_SHIPPED_FILES RELATIVE "${shipped}" "${shipped}/*")
  string(REGEX MATCHALL "calling init: [^\n]+" opened "${trace}")
  list(REMOVE_DUPLICATES opened)
  set(opened_shipped)
  foreach(file IN LISTS opened)
    string(REGEX REPLACE "^calling init: " "" file "${file}")
    get_filename_component(name "${file}" NAME)
    if(NOT name IN_LIST FSIM_SHIPPED_FILES)
      continue()
    endif()
    # A library with a shipped copy is opened from shipped/ only ...
    get_filename_component(directory "${file}" DIRECTORY)
    get_filename_component(directory "${directory}" REALPATH)
    if(NOT directory STREQUAL shipped)
      message(FATAL_ERROR "fsim opened ${file}, not its shipped copy")
    endif()
    list(APPEND opened_shipped "${name}")
  endforeach()
  # The SystemC bridge, SCV and the Accellera runtime are loaded only by
  # commands that touch SystemC.
  foreach(directory IN ITEMS vhdl sv)
    get_property(run_trace GLOBAL PROPERTY "FSIM_SHIPPED_OUTPUT_${directory}")
    string(REGEX MATCH
      "calling init: [^\n]*(libfsim_systemc|libsystemc|libscv)[^\n]*"
      systemc_init "${run_trace}")
    if(systemc_init)
      message(FATAL_ERROR
        "a ${directory} run without SystemC loaded it: ${systemc_init}")
    endif()
  endforeach()
  get_property(run_trace GLOBAL PROPERTY FSIM_SHIPPED_OUTPUT_systemc)
  if(NOT run_trace MATCHES "calling init: [^\n]*/libfsim_systemc[^\n]*")
    message(FATAL_ERROR "the SystemC runs did not load the SystemC bridge")
  endif()
  # ... and every shipped copy served a run.
  foreach(name IN LISTS FSIM_SHIPPED_FILES)
    if(NOT IS_SYMLINK "${shipped}/${name}" AND NOT name IN_LIST opened_shipped)
      message(FATAL_ERROR "no run opened the shipped ${name}")
    endif()
  endforeach()
endif()
message(STATUS "fsim ran on the shipped libraries")
