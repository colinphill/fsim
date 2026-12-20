-- fsim: top=bf_vhdl_extremum_null_constants std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A constant initialized with MAXIMUM or MINIMUM has the index range of the
-- operand returned, a null one too (IEEE 1076-2008 5.3.2.4, 6.4.2.2): MAXIMUM
-- of equal operands returns the left one, MINIMUM the right one.
entity bf_vhdl_extremum_null_constants is
end entity;

architecture test of bf_vhdl_extremum_null_constants is
  constant up : string(5 to 4) := "";
  constant down : string(9 downto 12) := "";
  constant word : string(3 to 4) := "ab";
  constant larger : string := maximum(up, down);
  constant smaller : string := minimum(up, down);
  constant least : string := minimum(word, up);
  constant most : string := maximum(up, word);
begin
  process
  begin
    assert larger'left = 5 and larger'right = 4 and larger'length = 0 and larger'ascending
      report "maximum " & integer'image(larger'left) & ":" & integer'image(larger'right)
      severity failure;
    assert smaller'left = 9 and smaller'right = 12 and smaller'length = 0 and not smaller'ascending
      report "minimum " & integer'image(smaller'left) & ":" & integer'image(smaller'right)
      severity failure;
    assert least'left = 5 and least'right = 4 and least'length = 0
      report "least " & integer'image(least'left) & ":" & integer'image(least'right)
      severity failure;
    assert most'left = 3 and most'right = 4 and most = "ab"
      report "most " & integer'image(most'left) & ":" & integer'image(most'right)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
