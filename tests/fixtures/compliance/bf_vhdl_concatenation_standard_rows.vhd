-- fsim: top=bf_vhdl_concatenation_standard_rows std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A concatenation of arrays whose rows are BIT_VECTOR or STRING values has one
-- index per row, whatever the length of a row (IEEE 1076-2008 9.2.5, 5.3.2.2).
entity bf_vhdl_concatenation_standard_rows is
end entity;

architecture test of bf_vhdl_concatenation_standard_rows is
  type bit_rows is array (natural range <>) of bit_vector;
  type text_rows is array (natural range <>) of string;
  constant one : bit_rows(1 to 1)(7 downto 6) := (1 => "10");
  constant two : bit_rows(4 to 5)(7 downto 6) := (others => "01");
  constant pair : bit_rows := one & two;
  constant chain : bit_rows := one & two & one;
  constant lines : text_rows(4 to 5)(5 downto 2) := (others => "1100");
  constant text : text_rows := lines & lines;

  function bounds(rows : text_rows) return string is
  begin
    return integer'image(rows'left) & ":" & integer'image(rows'right);
  end function;
  function bounds(rows : bit_rows) return string is
  begin
    return integer'image(rows'left) & ":" & integer'image(rows'right);
  end function;
begin
  process
  begin
    assert pair'left = 0 and pair'right = 2 and pair'length = 3
      report "two operands " & bounds(pair) severity failure;
    assert chain'left = 0 and chain'right = 3 and chain'length = 4
      report "three operands " & bounds(chain) severity failure;
    assert chain(0) = "10" and chain(2) = "01" and chain(3) = "10"
      report "elements" severity failure;
    assert bounds(one & two) = "0:2" report "actual " & bounds(one & two) severity failure;
    assert text'left = 0 and text'right = 3 and text(3) = "1100"
      report "string rows " & bounds(text) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
