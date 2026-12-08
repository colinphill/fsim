# SPDX-License-Identifier: Apache-2.0
# Runs the fsim executable on the shipped copies of the export-listed
# libraries (FSIM_SHIPPED_DIR, searched before the build tree's libraries):
# a function a shipped binary calls but the copy does not export fails here
# rather than in an installed fsim. On ELF every symbol binds at load.

foreach(FSIM_REQUIRED IN ITEMS
    FSIM_EXECUTABLE FSIM_SHIPPED_DIR FSIM_OUTPUT_DIR)
  if(NOT DEFINED ${FSIM_REQUIRED} OR "${${FSIM_REQUIRED}}" STREQUAL "")
    message(FATAL_ERROR "${FSIM_REQUIRED} is required")
  endif()
endforeach()

file(REMOVE_RECURSE "${FSIM_OUTPUT_DIR}")
file(MAKE_DIRECTORY "${FSIM_OUTPUT_DIR}/vhdl" "${FSIM_OUTPUT_DIR}/sv")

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
endfunction()

if(CMAKE_HOST_UNIX AND NOT CMAKE_HOST_APPLE)
  # The run must load the shipped copies, not the build tree's libraries.
  set(ENV{LD_TRACE_LOADED_OBJECTS} 1)
  execute_process(COMMAND "${FSIM_EXECUTABLE}" OUTPUT_VARIABLE loaded)
  unset(ENV{LD_TRACE_LOADED_OBJECTS})
  file(GLOB FSIM_SHIPPED_FILES RELATIVE "${FSIM_SHIPPED_DIR}"
    "${FSIM_SHIPPED_DIR}/*.so.*")
  foreach(file IN LISTS FSIM_SHIPPED_FILES)
    string(FIND "${loaded}" "${FSIM_SHIPPED_DIR}/${file}" at)
    if(at EQUAL -1)
      message(FATAL_ERROR "fsim did not load the shipped ${file}:\n${loaded}")
    endif()
  endforeach()
endif()

fsim_shipped_run(vhdl "" --version)
fsim_shipped_run(vhdl "" compile -q --standard 2008 shipped_vhdl.vhd)
fsim_shipped_run(vhdl "" elaborate -q work.shipped_vhdl)
fsim_shipped_run(vhdl "shipped vhdl count=20" simulate)
fsim_shipped_run(sv "" compile -q shipped_sv.sv)
fsim_shipped_run(sv "" elaborate -q work.shipped_sv)
fsim_shipped_run(sv "shipped sv count=20" simulate)
message(STATUS "fsim ran on the shipped libraries")
