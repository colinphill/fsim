-- fsim-expect: FSIM-VHDL-PSL-005 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- A PSL formal parameter is a parameter kind followed by its identifiers,
-- and formals are separated by ';' (IEEE 1850-2010 6.5, Syntax 6-57:
-- Formal_Parameter ::= Param_Spec PSL_Identifier { , PSL_Identifier }). A
-- name-first formal with a VHDL subtype and a default (`count : natural :=
-- 2`) is not PSL (F-K-V168).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_formal_name_first is
end entity;

architecture test of m45_psl_formal_name_first is
  signal clk, req : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl sequence old_form(count : natural := 2) is {req = '1'};
begin
end architecture;
