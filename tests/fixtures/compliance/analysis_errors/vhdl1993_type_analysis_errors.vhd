-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=7-22
-- fsim-expect: FSIM-VHDL-TYPE-002 std=1993 lines=25-42
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 2 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== t14_condition_bit_1993 ====
-- IEEE 1076-1993 8.7 (if statement): an if condition must be BOOLEAN; no implicit "??" before VHDL-2008.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 1993
entity t14 is
end entity;
architecture a of t14 is
  signal s : bit;
  signal o : bit;
begin
  process (s)
  begin
    if s then
      o <= '1';
    end if;
  end process;
end architecture;

-- ==== t48_synopsys_signed_unsigned_1993 ====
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
