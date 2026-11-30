-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- A PSL clock expression is a Boolean (IEEE 1850-2010 5.1.2, 6.1.1.1), a VHDL
-- condition (IEEE 1076-2019 9.2.9): a std_logic_vector is none (gate BD2
-- wave m44 F-K-V123; formerly FSIM-VHDL-PSL-011).
library ieee;
use ieee.std_logic_1164.all;

entity m44_psl_declaration_vector_clock is
end entity;

architecture test of m44_psl_declaration_vector_clock is
  signal vector_value : std_logic_vector(3 downto 0);
  -- psl property invalid_clock is always true @ vector_value;
begin
end architecture;
