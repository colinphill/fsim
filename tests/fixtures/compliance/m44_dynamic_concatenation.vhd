-- fsim: top=m44_dynamic_concatenation(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5 and 9.2.5: slices whose bounds are known only at run
-- time of objects of static length, concatenated into a value of the
-- objects' length (F-K-V142 R4d): the bound from a loop parameter, a
-- subprogram argument and the length of a STRING argument; ascending and
-- descending prefixes, null slices at either end, assignment and equality.
-- Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity m44_dynamic_concatenation is
end entity m44_dynamic_concatenation;

architecture t of m44_dynamic_concatenation is
  constant x : bit_vector(0 to 3) := "1101";
begin
  process
    variable failures : natural := 0;

    procedure check(name : string; got, expected : bit_vector) is
    begin
      if got /= expected then
        report name & " = " & to_string(got) & ", expected "
          & to_string(expected) severity error;
        failures := failures + 1;
      end if;
    end procedure;

    procedure check(name : string; got, expected : std_logic_vector) is
    begin
      if got /= expected then
        report name & " = " & to_string(got) & ", expected "
          & to_string(expected) severity error;
        failures := failures + 1;
      end if;
    end procedure;

    -- Rotation by an argument.
    procedure rotate(n : natural; expected : bit_vector) is
      variable y : bit_vector(0 to 3);
    begin
      y := x(n to 3) & x(0 to n - 1);
      check("rotate " & integer'image(n), y, expected);
    end procedure;

    -- Rotation by the length of a STRING argument, of a descending
    -- STD_LOGIC_VECTOR.
    procedure rotate_string(s : string; expected, left : std_logic_vector) is
      variable v : std_logic_vector(7 downto 0) := "1011001X";
      variable z : std_logic_vector(7 downto 0);
    begin
      z := v(s'length - 1 downto 0) & v(7 downto s'length);
      check("rotate_string " & s, z, expected);
      z := v(7 - s'length downto 0) & v(7 downto 8 - s'length);
      check("rotate_string left " & s, z, left);
    end procedure;
    variable y : bit_vector(0 to 3);
    variable w : bit_vector(0 to 5);
    variable eq : natural := 0;
  begin
    for n in 0 to 4 loop
      y := x(n to 3) & x(0 to n - 1);
      case n is
        when 0 => check("loop 0", y, "1101");
        when 1 => check("loop 1", y, "1011");
        when 2 => check("loop 2", y, "0111");
        when 3 => check("loop 3", y, "1110");
        when others => check("loop 4", y, "1101");
      end case;
      if x(0 to n - 1) & x(n to 3) = x then
        eq := eq + 1;
      end if;
      -- A dynamic slice between static operands.
      w := '0' & x(n to 3) & x(0 to n - 1) & '0';
      check("framed " & integer'image(n), w, '0' & y & '0');
    end loop;
    if eq /= 5 then
      report "equality count " & integer'image(eq) severity error;
      failures := failures + 1;
    end if;
    rotate(0, "1101");
    rotate(2, "0111");
    rotate(4, "1101");
    rotate_string("a", "X1011001", "011001X1");
    rotate_string("abc", "01X10110", "1001X101");
    rotate_string("abcdefg", "011001X1", "X1011001");
    if failures = 0 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture t;
