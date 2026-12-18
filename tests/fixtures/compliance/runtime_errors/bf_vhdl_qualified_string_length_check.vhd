-- fsim-expect-run: top=bf_vhdl_qualified_string_length_check std=2008
-- fsim-expect-text: bf_vhdl_qualified_string_length_check.vhd:22:18: fatal[FSIM-RUN-CHECK]: VHDL qualified expression value length does not match
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.5: evaluating a qualified expression converts its
-- operand to the subtype the type mark denotes; s3'(s(x'range)) of a slice
-- two elements long, with s3 a STRING subtype three elements long, is an
-- error (KF-1217-55: the two elements were taken). The call with a slice
-- of the subtype's length runs first. xsim 2025.2 reports it when it
-- elaborates; nvc takes three elements from the prefix.
entity bf_vhdl_qualified_string_length_check is
end entity;

architecture sim of bf_vhdl_qualified_string_length_check is
  subtype s3 is string(1 to 3);
  function mk(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
  procedure q(s : string; x : string) is
  begin
    report "'" & s3'(s(x'range)) & "'";
  end procedure;
begin
  process
    variable va : string(1 to 5) := "abcde";
  begin
    q(va, mk(2, 4));
    q(va, mk(2, 3));
    report "not reached" severity failure;
    wait;
  end process;
end architecture;
