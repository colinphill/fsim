-- fsim: top=bf_vhdl_qualified_literal_concatenation_constant_slices(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A constant initialized by an element concatenated with a string literal
-- qualified by STD_LOGIC_VECTOR or INTEGER_VECTOR has its value's length and
-- index range (9.2.5, 9.3.5); slices of it by a formal's range compare with a
-- null constant and with each other (9.2.3).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_qualified_literal_concatenation_constant_slices is
end entity;

architecture sim of bf_vhdl_qualified_literal_concatenation_constant_slices is
  constant ku : std_logic_vector := std_ulogic'('W') & std_logic_vector'("10XZ01UH");
  constant cn : std_logic_vector(3 to 2) := (others => 'W');
  constant bu : bit_vector := bit'('1') & bit_vector'("0110");
  constant bn : bit_vector(5 to 4) := (others => '0');
begin
  process
    variable v24 : std_logic_vector(2 to 4);
    variable b13 : bit_vector(1 to 3);
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(x : std_logic_vector; y : bit_vector) is
    begin
      check(ku'length = 9 and ku'left = 0 and ku'right = 8, "ku bounds");
      check(ku(x'range) /= cn, "slice /= null");
      check(not (ku(x'range) = cn), "slice = null");
      check(not (cn = ku(x'range)), "null = slice");
      check(not (ku(x'range) < cn), "slice < null");
      check(cn < ku(x'range), "null < slice");
      check(ku(x'range) = "0XZ", "slice value");
      check(ku(2 to 4) /= cn, "static slice /= null");
      check(bu(y'range) /= bn, "bit slice /= null");
      check(bu(y'range) = "011", "bit slice value");
    end procedure;
  begin
    u(v24, b13);
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;
