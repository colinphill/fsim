-- fsim: top=bf_vhdl_runtime_range_slice_equality_of_other_length(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice by a formal's range compared for equality with an array of static
-- length: arrays of different lengths are unequal, with no error (9.2.3);
-- equal lengths compare their elements.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_runtime_range_slice_equality_of_other_length is
end entity;

architecture sim of bf_vhdl_runtime_range_slice_equality_of_other_length is
  type iv is array (natural range <>) of integer;
  constant b8 : bit_vector(1 to 8) := "10110100";
  constant l8 : std_logic_vector(1 to 8) := "10XZ01UH";
  constant i8 : iv(1 to 8) := (1, 2, 3, 4, 5, 6, 7, 8);
begin
  process
    variable w24 : bit_vector(2 to 4);
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(x : bit_vector) is
      variable v2 : bit_vector(1 to 2) := "01";
    begin
      check(not (b8(x'range) = v2), "bit = shorter");
      check(b8(x'range) /= v2, "bit /= shorter");
      check(not (b8(x'range) = b8), "bit = longer");
      check(b8(x'range) = "011", "bit = same length");
      check(not ("01" = b8(x'range)), "shorter = bit");
      check(not (l8(x'range) = l8(1 to 2)), "slv = shorter");
      check(l8(x'range) /= "0XZ01", "slv /= longer");
      check(l8(x'range) = "0XZ", "slv = same length");
      check(not (i8(x'range) = i8(5 to 6)), "int = shorter");
      check(i8(x'range) /= (2, 3), "int /= aggregate");
      check(i8(x'range) = i8(2 to 4), "int = same length");
    end procedure;
  begin
    u(w24);
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;
