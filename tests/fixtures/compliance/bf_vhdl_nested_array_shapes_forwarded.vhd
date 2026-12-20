-- fsim: top=bf_vhdl_nested_array_shapes_forwarded std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An array of arrays of unconstrained vectors passed on from one procedure to another and to a function takes
-- its index ranges from each call's actual (IEEE 1076-2008 4.2.2.2, 5.3.2.2), also when calls with different
-- numbers of rows follow each other.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_vhdl_nested_array_shapes_forwarded_pkg is
  type pair_t is array (natural range <>) of unsigned;
  type pairs_t is array (natural range <>) of pair_t;
  function within(value : unsigned; ranges : pairs_t) return boolean;
  procedure check(value : in unsigned; ranges : in pairs_t; expected : in boolean);
  procedure check(value : in std_logic_vector; ranges : in pairs_t; expected : in boolean);
end package;

package body bf_vhdl_nested_array_shapes_forwarded_pkg is
  function within(value : unsigned; ranges : pairs_t) return boolean is
  begin
    for i in ranges'range loop
      if value >= ranges(i)(0) and value <= ranges(i)(1) then
        return true;
      end if;
    end loop;
    return false;
  end function;

  procedure check(value : in unsigned; ranges : in pairs_t; expected : in boolean) is
  begin
    assert within(value, ranges) = expected
      report integer'image(to_integer(value)) & " in " & integer'image(ranges'length) & " ranges, first "
        & to_hstring(ranges(0)(0)) & " to " & to_hstring(ranges(0)(1))
      severity failure;
  end procedure;

  procedure check(value : in std_logic_vector; ranges : in pairs_t; expected : in boolean) is
  begin
    check(unsigned(value), ranges, expected);
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_vhdl_nested_array_shapes_forwarded_pkg.all;

entity bf_vhdl_nested_array_shapes_forwarded is
end entity;

architecture test of bf_vhdl_nested_array_shapes_forwarded is
  constant one : pairs_t(0 to 0)(0 to 1)(3 downto 0) := (0 => (x"0", x"3"));
  constant two : pairs_t(0 to 1)(0 to 1)(3 downto 0) := ((x"0", x"3"), (x"7", x"B"));
  constant three : pairs_t(0 to 2)(0 to 1)(7 downto 0) := ((x"01", x"03"), (x"20", x"30"), (x"F0", x"FE"));
begin
  process
    variable v : std_logic_vector(3 downto 0);
    variable w : std_logic_vector(7 downto 0);
  begin
    for i in 0 to 15 loop
      v := std_logic_vector(to_unsigned(i, 4));
      check(v, one, i <= 3);
      check(v, two, i <= 3 or (i >= 7 and i <= 11));
      check(v, (0 => (x"0", x"3")), i <= 3);
      check(v, ((x"0", x"3"), (x"7", x"B")), i <= 3 or (i >= 7 and i <= 11));
      check(unsigned(v), ((x"0", x"3"), (x"7", x"B")), i <= 3 or (i >= 7 and i <= 11));
    end loop;
    for i in 0 to 255 loop
      w := std_logic_vector(to_unsigned(i, 8));
      check(w, three, (i >= 1 and i <= 3) or (i >= 32 and i <= 48) or (i >= 240 and i <= 254));
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
