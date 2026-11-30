-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- A name a PSL declaration's body applies to a formal (`missing_fn(a)`)
-- denotes a declaration visible in the declaring region (IEEE 1850-2010
-- 6.5, 5.1.2; IEEE 1076-2019 12.3): it is checked where the declaration is
-- written, though no directive instantiates it (F-K-V167). The formal itself
-- is no name of the region.
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_formal_call_unresolved_name is
end entity;

architecture test of m45_psl_formal_call_unresolved_name is
  signal clk : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl property unresolved_call(boolean a) is always missing_fn(a);
begin
end architecture;
