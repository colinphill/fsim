-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- A name in a PSL declaration's HDL Boolean denotes a declaration visible in
-- the declaring region (IEEE 1850-2010 5.1.2, IEEE 1076-2019 12.3): the
-- declaration is checked where it is declared, though no directive uses it
-- (gate BD2 wave m44 F-K-V123; formerly FSIM-VHDL-PSL-017).
library ieee;
use ieee.std_logic_1164.all;

entity m44_psl_declaration_unresolved_name is
end entity;

architecture test of m44_psl_declaration_unresolved_name is
  signal clk : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl property unresolved is always missing_name;
begin
end architecture;
