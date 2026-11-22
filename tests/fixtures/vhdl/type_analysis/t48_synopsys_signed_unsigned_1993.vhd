-- SPDX-License-Identifier: Apache-2.0
-- STD_LOGIC_SIGNED and STD_LOGIC_UNSIGNED both declare
-- "+" (STD_LOGIC_VECTOR, STD_LOGIC_VECTOR) return STD_LOGIC_VECTOR. Homographs
-- made potentially visible by two use clauses are subprograms, so both are
-- made directly visible (IEEE 1076-1993 10.4) and the operator has two
-- interpretations (10.5).
-- Expected: FSIM-VHDL-TYPE-002.
-- fsim-standard: 1993
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_signed.all;
use ieee.std_logic_unsigned.all;
entity t48 is
end entity;
architecture rtl of t48 is
  signal left_value, right_value, sum_value : std_logic_vector(7 downto 0);
begin
  sum_value <= left_value + right_value;
end architecture;
