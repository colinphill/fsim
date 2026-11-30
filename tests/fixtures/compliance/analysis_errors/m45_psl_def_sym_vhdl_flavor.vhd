-- fsim-expect: FSIM-VHDL-PSL-002 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- DEF_SYM of the VHDL flavor is `is` (IEEE 1850-2010 4.3.2.9, Syntax 4-10:
-- SystemVerilog and Verilog `=`, GDL `:=`), so a VHDL PSL declaration
-- written with `=` lacks its DEF_SYM (F-K-V170).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_def_sym_vhdl_flavor is
end entity;

architecture test of m45_psl_def_sym_vhdl_flavor is
  signal clk, req : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl boolean requested = req = '1';
begin
end architecture;
