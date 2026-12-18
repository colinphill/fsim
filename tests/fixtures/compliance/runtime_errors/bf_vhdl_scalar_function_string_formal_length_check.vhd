-- fsim-expect-run: top=bf_vhdl_scalar_function_string_formal_length_check std=2008
-- fsim-expect-text: bf_vhdl_scalar_function_string_formal_length_check.vhd:22:46: fatal[FSIM-RUN-CHECK]: VHDL actual length does not match its subtype's length 3
-- SPDX-License-Identifier: Apache-2.0
-- The actual of a constrained STRING formal has the formal's length (IEEE
-- 1076-2008 4.2.2.1, 14.6), also when the function returns a scalar that
-- only the formal's subtype gives (`return s'length`): the call was folded
-- to 3 without checking the actual.
entity bf_vhdl_scalar_function_string_formal_length_check is
end entity;

architecture sim of bf_vhdl_scalar_function_string_formal_length_check is
  subtype s3 is string(1 to 3);
  function n3(s : s3) return integer is
  begin
    return s'length;
  end function;
begin
  process
    variable vc : string(1 to 5) := "abcde";
    variable i : integer := 2;
  begin
    report "unexpected: " & integer'image(n3(vc(1 to i)));
    wait;
  end process;
end architecture;
