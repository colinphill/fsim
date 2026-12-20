-- fsim: top=bf_vhdl_scalar_left_logical_operators std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A logical operator of a scalar and an array gives an array of the array
-- operand's length, whichever operand is on the left (IEEE 1076-2008 9.2.2).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_scalar_left_logical_operators is
end entity;

architecture test of bf_vhdl_scalar_left_logical_operators is
  function copy (value : unsigned) return unsigned is
  begin
    return value;
  end function;

  signal driven : unsigned(3 downto 0);
  signal one : std_ulogic := '1';
  signal bits : signed(3 downto 0) := "0110";
  signal result : signed(3 downto 0);
begin
  result <= one xor bits;

  process
    variable count : unsigned(3 downto 0) := "0101";
    variable set : std_ulogic := '1';
    variable clear : std_ulogic := '0';
    variable target : unsigned(3 downto 0);
    variable vector : std_logic_vector(3 downto 0) := "0011";
    variable flag : bit := '1';
    variable flags : bit_vector(0 to 4) := "01010";
  begin
    target := set or count;
    assert target = "1111" report "or" severity failure;
    target := set and count;
    assert target = "0101" report "and" severity failure;
    target := clear nor count;
    assert target = "1010" report "nor" severity failure;
    target := set nand count;
    assert target = "1010" report "nand" severity failure;
    target := clear xnor count;
    assert target = "1010" report "xnor" severity failure;
    target := count xor set;
    assert target = "1010" report "right operand" severity failure;
    target := (others => '0');
    target(2 downto 0) := set xor count(2 downto 0);
    assert target = "0010" report "slice" severity failure;
    assert copy(set or count) = "1111" report "actual" severity failure;
    assert copy(set or count)'length = 4 report "length" severity failure;
    assert (set or count) = 15 report "comparison" severity failure;
    assert to_integer(set xor count) = 10 report "conversion" severity failure;
    vector := set xor vector;
    assert vector = "1100" report "vector" severity failure;
    flags := flag xor flags;
    assert flags = "10101" report "bits" severity failure;
    driven <= set xor count;
    wait for 1 ns;
    assert driven = "1010" report "signal" severity failure;
    assert result = "1001" report "concurrent" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
