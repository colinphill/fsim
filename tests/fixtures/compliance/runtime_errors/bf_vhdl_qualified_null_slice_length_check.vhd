-- fsim-expect-run: top=bf_vhdl_qualified_null_slice_length_check std=2008
-- fsim-expect-text: qualified expression value length does not match
-- SPDX-License-Identifier: Apache-2.0
-- A qualified expression of a constrained STRING subtype takes only a value
-- of its length (IEEE 1076-2008 9.3.5); a null slice by a static range
-- attribute has length 0.
entity bf_vhdl_qualified_null_slice_length_check is
end entity;

architecture sim of bf_vhdl_qualified_null_slice_length_check is
  subtype T24 is string(2 to 4);
  constant cn : string(3 to 2) := (others => 'q');
  procedure show(v : string) is
  begin
    report integer'image(v'left) & "," & integer'image(v'right) & " '" & v & "'";
  end procedure;
begin
  process
    variable v8 : string(1 to 8) := "abcdefgh";
  begin
    show(T24'(v8(cn'range)));
    report "FAIL: no length error";
    wait;
  end process;
end architecture;
