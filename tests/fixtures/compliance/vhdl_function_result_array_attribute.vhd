-- fsim: top=vhdl_function_result_array_attribute(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The prefix of an array attribute may be a function call: the attribute
-- applies to the array value the call returns (IEEE 1076-2008 16.2.3,
-- 8.1). A parameterless call written as a simple name is such a prefix in
-- a constant initializer and in an index constraint as well as in a
-- process.
entity vhdl_function_result_array_attribute is
end entity;

architecture test of vhdl_function_result_array_attribute is
  function f return bit_vector is
  begin
    return "10110";
  end function;
  constant c : integer := f'length;
  constant h : integer := f'high;
  signal s : bit_vector(1 to f'length);
begin
  process
  begin
    assert c = 5 report "f'length in a constant" severity failure;
    assert h = 4 report "f'high in a constant" severity failure;
    assert s'length = 5 report "f'length in an index constraint"
      severity failure;
    assert f'length = 5 and f'left = 0 report "f'length in a process"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
