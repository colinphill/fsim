-- SPDX-License-Identifier: Apache-2.0
-- fsim: top=bf_vhdl_concatenation_chain_bounds std=2008
-- The index range of a chain of "&" (IEEE 1076-2008 9.2.5): with every
-- operand a null array the result is the last one, however the chain is
-- nested; otherwise it starts at the index subtype's leftmost value. Rows of
-- an array of arrays keep their own bounds.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_concatenation_chain_bounds is
end entity;

architecture test of bf_vhdl_concatenation_chain_bounds is
  type ints is array (natural range <>) of integer;
  type rows is array (natural range <>) of std_logic_vector;

  function bounds(v : ints) return string is
  begin
    return integer'image(v'left) & " " & integer'image(v'right) & " " & integer'image(v'length);
  end function;

  function text_bounds(s : string) return string is
  begin
    return integer'image(s'left) & " " & integer'image(s'right);
  end function;

  function row_bounds(r : rows) return string is
  begin
    return integer'image(r'length) & " " & integer'image(r(r'left)'left) & " "
      & integer'image(r(r'left)'right);
  end function;

  function name(constant n : natural) return string is
  begin
    return "n" & integer'image(n);
  end function;

  constant a : ints(5 to 4) := (others => 0);
  constant b : ints(9 downto 12) := (others => 0);
  constant c : ints(3 to 1) := (others => 0);
  constant d : ints(7 to 8) := (1, 2);
  constant r1 : rows(0 to 0)(5 downto 2) := (0 => "0101");
  constant r2 : rows(3 to 3)(5 downto 2) := (3 => "1100");
  constant chain : string := name(1) & ", " & name(2) & ", " & name(3) & ": "
    & name(4) & "/" & name(5) & "/" & name(6);
begin
  process
    variable failures : natural := 0;
    procedure check(constant got, want : in string; constant what : in string) is
    begin
      if got /= want then
        report what & ": " & got & ", expected " & want severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    check(bounds(a & b & c), "3 1 0", "left nested");
    check(bounds(a & (c & b)), "9 12 0", "right nested");
    check(bounds((a & b) & (c & a)), "5 4 0", "nested on both sides");
    check(bounds((a & b) & (c & d)), "0 1 2", "last not null");
    check(bounds(a & d & c), "0 1 2", "middle not null");
    check(row_bounds(r1 & r2), "2 5 2", "two rows");
    check(row_bounds(r1 & r2 & r1), "3 5 2", "three rows");
    check(row_bounds(r1 & (r2 & r1) & r2), "4 5 2", "nested rows");
    check(chain, "n1, n2, n3: n4/n5/n6", "chain");
    check(text_bounds(name(1) & ", " & name(23) & ", " & name(456)), "1 13", "text");
    check(text_bounds("" & name(1) & "" & ("" & name(2))), "1 4", "text with null parts");
    if failures = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
