-- fsim-expect: FSIM-VHDL-TYPE-007 std=2008
-- fsim-expect-text: the prefix of an indexed or slice name is a type conversion
-- SPDX-License-Identifier: Apache-2.0
-- The prefix of a slice name is a name or a function call, not a type conversion (IEEE 1076-2008
-- 8.1, 8.5).
entity bf_vhdl_conversion_slice_prefix is
end entity;

architecture test of bf_vhdl_conversion_slice_prefix is
begin
  process
    variable text : string(1 to 6) := "abcdef";
  begin
    report string(text)(2 to 3);
    wait;
  end process;
end architecture;
