-- fsim: top=bf_vhdl_open_rows_actuals std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 6.5.2, 9.3.3.3: an aggregate of rows, positional or named, as the actual of a formal whose
-- index range and element index ranges are all open gives the formal both.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_open_rows_actuals is
end entity;

architecture sim of bf_vhdl_open_rows_actuals is
  type real_rows is array (natural range <>) of real_vector;
  type int_rows is array (natural range <>) of integer_vector;
  type words is array (natural range <>) of unsigned;
  type word_rows is array (natural range <>) of words;

  function hit(v : real; r : real_rows) return integer is
  begin
    for i in r'range loop
      if v >= r(i)(0) and v <= r(i)(1) then
        return i;
      end if;
    end loop;
    return -1;
  end function;

  function hit(v : integer; r : int_rows) return integer is
  begin
    for i in r'range loop
      if v >= r(i)(0) and v <= r(i)(1) then
        return i;
      end if;
    end loop;
    return -1;
  end function;

  function hit(v : unsigned; r : word_rows) return integer is
  begin
    for i in r'range loop
      if v >= r(i)(0) and v <= r(i)(1) then
        return i;
      end if;
    end loop;
    return -1;
  end function;

  procedure check(got, want : integer) is
  begin
    assert got = want report "got " & integer'image(got) & ", expected " & integer'image(want) severity failure;
  end procedure;
begin
  process
    variable lo : unsigned(127 downto 0) := x"0F000000000000000000000000000000";
    variable hi : unsigned(127 downto 0) := x"0F000000000000000000000000000008";
  begin
    check(hit(8.5, ((-5.7, -5.2), (-1.0, 1.0), (8.0, 9.0))), 2);
    check(hit(0.5, ((-5.7, -5.2), (-1.0, 1.0))), 1);
    check(hit(0.5, (0 => (0.0, 1.0))), 0);
    check(hit(8, ((-5, -4), (-1, 1), (8, 9))), 2);
    check(hit(8, (3 => (7, 9))), 3);
    check(hit(lo + 1, (0 => (lo, hi))), 0);
    check(hit(lo + 12, ((lo, hi), (hi, hi + 8))), 1);
    check(hit(lo + 99, ((lo, hi), (hi, hi + 8))), -1);
    report "ACCEPTED";
    wait;
  end process;
end architecture;
