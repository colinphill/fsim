-- fsim-expect: FSIM-VHDL-PSL-014 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- RANGE_SYM of the VHDL flavor is `to` (IEEE 1850-2010 4.3.2.7: `:` is the
-- Verilog and SystemVerilog flavors' RANGE_SYM), so `[*1:3]` in a VHDL PSL
-- repetition is not a range (F-K-V173, owner 11-28).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_colon_range_vhdl_flavor is
end entity;

architecture test of m45_psl_colon_range_vhdl_flavor is
  signal clk, req : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl sequence colon_range is {req = '1'[*1:3]};
begin
end architecture;
