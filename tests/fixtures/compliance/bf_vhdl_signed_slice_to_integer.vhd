-- fsim: top=bf_vhdl_signed_slice_to_integer(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice of a SIGNED is a SIGNED (IEEE 1076-2008 8.5): TO_INTEGER of it
-- is the two's complement value of the slice (NUMERIC_STD, NUMERIC_BIT).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_signed_slice_to_integer is
end entity;

architecture sim of bf_vhdl_signed_slice_to_integer is
  function low_pair(s : signed) return integer is
  begin
    return to_integer(s(s'right + 1 downto s'right));
  end function;
begin
  process
    variable s : signed(7 downto 0) := "11111010";
  begin
    assert to_integer(s(1 downto 0)) = -2
      report "slice: " & integer'image(to_integer(s(1 downto 0))) severity failure;
    assert to_integer(s(7 downto 7)) = -1 report "one bit" severity failure;
    assert to_integer(s(4 downto 2)) = -2 report "middle" severity failure;
    assert low_pair(s) = -2 report "formal slice" severity failure;
    assert to_integer(s(6 downto 0)) = -6 report "wide" severity failure;
    report "PASS";
    wait;
  end process;
  bit_signed : block is
    use ieee.numeric_bit.all;
  begin
    process
      variable b : ieee.numeric_bit.signed(5 downto 0) := ('0', '1', '1', '1', '0', '1');
    begin
      assert ieee.numeric_bit.to_integer(b(3 downto 1)) = -2
        report "numeric_bit" severity failure;
      wait;
    end process;
  end block;
end architecture;
