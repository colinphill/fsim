-- fsim: top=bf_vhdl_range_attribute_slice_relation_runtime_lengths(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An equality relation (9.2.3) of a slice by a range attribute of an
-- object of static length (8.5), whose range only run time gives, with a
-- value whose length only run time gives (an unconstrained formal or a
-- slice of one): equal lengths and equal elements, whatever the bounds.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_range_attribute_slice_relation_runtime_lengths is
end entity;

architecture sim of bf_vhdl_range_attribute_slice_relation_runtime_lengths is
  constant c8 : std_logic_vector(1 to 8) := "10XZ01UH";
  constant d8 : std_logic_vector(8 downto 1) := "10XZ01UH";
  constant b8 : bit_vector(1 to 8) := "10110100";
  type iv is array (natural range <>) of integer;
  constant i8 : iv(1 to 8) := (1, 2, 3, 4, 5, 6, 7, 8);
begin
  process
    variable ok : boolean := true;
    procedure check(tag : string; got, want : boolean) is
    begin
      if got /= want then
        report tag & ": got " & boolean'image(got) severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(f : std_logic_vector; x : std_logic_vector; xd : std_logic_vector;
                xn : std_logic_vector; g : bit_vector; y : bit_vector;
                h : iv; z : iv) is
    begin
      check("both run-time", c8(x'range) = f(x'range), true);
      check("written right", c8(x'range) = f(2 to 4), true);
      check("formal right", c8(x'range) = f, false);
      check("formal left", f = c8(x'range), false);
      check("other part", c8(x'range) = f(3 to 5), false);
      check("not equal", c8(x'range) /= f(x'range), false);
      check("descending", d8(xd'range) = f(5 to 7), true);
      check("reverse range", d8(x'reverse_range) = f(5 to 7), true);
      check("null range", c8(xn'range) = f(xn'range), true);
      check("null against elements", c8(xn'range) = f(x'range), false);
      check("bit", b8(y'range) = g(y'range), true);
      check("bit unequal", b8(y'range) = g(1 to 3), false);
      check("integer", i8(z'range) = h(z'range), true);
    end procedure;
    variable v8 : std_logic_vector(1 to 8) := "10XZ01UH";
    variable v24 : std_logic_vector(2 to 4);
    variable v42 : std_logic_vector(4 downto 2);
    variable vn : std_logic_vector(5 to 4);
    variable w8 : bit_vector(1 to 8) := "10110100";
    variable w24 : bit_vector(2 to 4);
    variable j8 : iv(1 to 8) := (1, 2, 3, 4, 5, 6, 7, 8);
    variable j24 : iv(2 to 4);
  begin
    u(v8, v24, v42, vn, w8, w24, j8, j24);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
