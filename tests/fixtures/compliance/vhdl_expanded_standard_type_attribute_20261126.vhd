-- fsim: top=vhdl_expanded_standard_type_attribute_20261126(rtl) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The prefix of a scalar type attribute may be an expanded name of a type
-- or subtype declared in STD.STANDARD (IEEE 1076-2008 8.3, 16.2.2, 16.3):
-- `std.standard.time'low` denotes the same value as `time'low`, in a
-- constant initializer and in a variable assignment.
entity vhdl_expanded_standard_type_attribute_20261126 is
end entity;

architecture rtl of vhdl_expanded_standard_type_attribute_20261126 is
  constant c_low : std.standard.integer := std.standard.integer'low;
begin
  process
    variable low : std.standard.time;
    variable n : std.standard.natural;
  begin
    low := std.standard.time'low;
    n := std.standard.natural'high;
    assert low = time'low
      report "std.standard.time'low differs from time'low" severity failure;
    assert std.standard.time'high = time'high
      report "std.standard.time'high differs from time'high" severity failure;
    assert n = integer'high
      report "std.standard.natural'high differs from integer'high" severity failure;
    assert c_low = integer'low
      report "std.standard.integer'low differs from integer'low" severity failure;
    assert std.standard.boolean'high and not std.standard.boolean'low
      report "std.standard.boolean'high/'low wrong" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
