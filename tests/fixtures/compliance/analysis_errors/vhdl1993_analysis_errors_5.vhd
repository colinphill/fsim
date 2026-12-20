-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=9-24
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=27-46
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=49-64
-- fsim-expect: FSIM-VHDL-TYPE-002 std=1993 lines=67-84
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 4 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== vhdl_attribute_base_of_object_prefix ====
-- IEEE 1076-2019 16.2.2 (1076-1993 14.1): the prefix of 'BASE is a type or
-- subtype mark. `A'BASE` of the variable A has no interpretation, and so
-- neither has the attribute name `A'BASE'LEFT` whose prefix it is.
entity vhdl_attribute_base_of_object_prefix is
end entity;

architecture a of vhdl_attribute_base_of_object_prefix is
begin
  process
    type ii is range 1 to 1000;
    variable a : ii := 3;
  begin
    assert a'base'left /= 11 severity failure;
    wait;
  end process;
end architecture;

-- ==== vhdl_partial_function_result_indexing_20261013 ====
-- IEEE 1076-1993 6.1 and 8.4: an indexed-name group supplies one index
-- for each dimension of the current array subtype.
entity vhdl_partial_function_result_indexing is
end entity;

architecture a of vhdl_partial_function_result_indexing is
  type matrix_t is array (1 to 2, 1 to 2) of integer;
  constant matrix_value : matrix_t := ((1, 2), (3, 4));

  function F(A : integer) return matrix_t is
  begin
    return matrix_value;
  end function;
begin
  process
    variable selected : integer := F(0)(1);
  begin
    wait;
  end process;
end architecture;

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
