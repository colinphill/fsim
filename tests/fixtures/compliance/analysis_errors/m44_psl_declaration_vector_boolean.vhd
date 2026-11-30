-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
-- A PSL Boolean is a VHDL condition (IEEE 1850-2010 5.1.2, IEEE 1076-2019
-- 9.2.9): a std_logic_vector is no BOOLEAN, and the condition operator does
-- not apply to it (gate BD2 wave m44 F-K-V123; formerly FSIM-VHDL-PSL-012).
library ieee;
use ieee.std_logic_1164.all;

entity m44_psl_declaration_vector_boolean is
end entity;

architecture test of m44_psl_declaration_vector_boolean is
  signal vector_value : std_logic_vector(3 downto 0);
  -- psl boolean vector_sample is vector_value;
begin
end architecture;
