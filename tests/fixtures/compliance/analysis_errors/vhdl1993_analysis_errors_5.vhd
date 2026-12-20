-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=7-22
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=25-44
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 2 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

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
