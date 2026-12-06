-- fsim: top=bf_uvvm_std_match_runtime_slices(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- NUMERIC_STD STD_MATCH (L, R: STD_ULOGIC_VECTOR) of two slices whose bounds
-- are known only at run time (IEEE 1076-2008 16.8.5, 8.5): equal lengths and
-- MATCH_TABLE elements ('-' matches all, 0/L and 1/H). UVVM methods_pkg
-- matching_values: std_match(a_value1(v_min_length - 1 downto 0), ...).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity bf_uvvm_std_match_runtime_slices is
end entity;
architecture t of bf_uvvm_std_match_runtime_slices is
  function matching(constant value1 : in std_logic_vector; constant value2 : in std_logic_vector) return boolean is
    alias a_value1 : std_logic_vector(value1'length - 1 downto 0) is value1;
    alias a_value2 : std_logic_vector(value2'length - 1 downto 0) is value2;
    variable v_min_length : natural := minimum(a_value1'length, a_value2'length);
  begin
    return std_match(a_value1(v_min_length - 1 downto 0), a_value2(v_min_length - 1 downto 0));
  end function;
begin
  process
    variable x : std_logic_vector(7 downto 0) := x"A5";
    variable y : std_logic_vector(0 to 5) := "10-1-1";
  begin
    assert matching(x, y) report "FAIL 1" severity failure;
    assert not matching(x, "000000") report "FAIL 2" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
