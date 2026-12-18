-- fsim-expect-run: top=bf_vhdl_qualified_constrained_null_slice_length std=2008
-- fsim-expect-text: VHDL array length 0 does not match its target's length
-- SPDX-License-Identifier: Apache-2.0
-- A qualified expression converts its operand to the subtype of its type
-- mark (IEEE 1076-2008 9.3.5): a null slice with run-time bounds qualified
-- by a constrained subtype of three elements is a length error.
entity bf_vhdl_qualified_constrained_null_slice_length is
end entity;

architecture sim of bf_vhdl_qualified_constrained_null_slice_length is
  subtype T is bit_vector;
  subtype T24 is bit_vector(2 to 4);
  function nl(s : T) return integer is
  begin
    return s'length;
  end function;
begin
  process
    variable v8 : T(1 to 8) := "10110100";
    variable k : integer := 3;
    variable m : integer := 2;
  begin
    report integer'image(nl(T24'(v8(k to m))));
    wait;
  end process;
end architecture;
