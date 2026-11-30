-- fsim-expect: FSIM-VHDL-PSL-014 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- eventually! takes no range (IEEE 1850-2010 6.2.1.3.3); the bounded
-- forms are next_e and next_a (6.2.1.4), so `eventually[1 to 3]` is not a
-- PSL property (F-K-V173, owner 11-28).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_ranged_eventually is
end entity;

architecture test of m45_psl_ranged_eventually is
  signal clk, ack : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl property ranged is eventually[1 to 3] ack = '1';
begin
end architecture;
