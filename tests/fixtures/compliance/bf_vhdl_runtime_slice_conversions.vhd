-- fsim: top=bf_vhdl_runtime_slice_conversions std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 9.3.6: a slice whose bounds are known only when it is
-- evaluated converts to another unconstrained array type, with its elements
-- and its bounds, as an actual, an operand and an assigned value.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_runtime_slice_conversions is end entity;
architecture sim of bf_vhdl_runtime_slice_conversions is
  type int_array is array (natural range <>) of integer;
  type nat_array is array (natural range <>) of natural;
  function digits_of(v : nat_array) return integer is
    variable t : integer := 0;
  begin
    for i in v'range loop
      t := t * 10 + v(i);
    end loop;
    return t;
  end function;
  -- 100 * the number of ones + 10 * 'left + 'right
  function count(v : std_logic_vector) return integer is
    variable t : integer := 0;
  begin
    for i in v'range loop
      if v(i) = '1' then
        t := t + 1;
      end if;
    end loop;
    return t * 100 + v'left * 10 + v'right;
  end function;
  function count_unsigned(v : unsigned) return integer is
  begin
    return count(std_logic_vector(v));
  end function;
begin
  process
    variable v : int_array(0 to 5) := (0, 1, 2, 3, 4, 5);
    variable w : nat_array(0 to 2) := (9, 9, 9);
    variable u : unsigned(7 downto 0) := x"b7";
    variable s : std_logic_vector(7 downto 0) := x"b7";
    variable n : natural := 3;
  begin
    wait for 1 ns;
    assert digits_of(nat_array(v(1 to n))) = 123 report "actual" severity failure;
    assert digits_of(nat_array(v(n to 2))) = 0 report "null slice" severity failure;
    assert count(std_logic_vector(u(n downto 1))) = 231
      report "vector actual" severity failure;
    assert count_unsigned(unsigned(s(n downto 1))) = 231
      report "passed on" severity failure;
    assert to_integer(unsigned(s(n downto 1))) = 3
      report "to_integer" severity failure;
    assert to_integer(signed(s(n - 1 downto 0))) = -1
      report "signed to_integer" severity failure;
    assert unsigned(s(n downto 1)) + 1 = 4 report "sum" severity failure;
    assert nat_array(v(1 to n)) = (1, 2, 3) report "relation" severity failure;
    w(0 to n - 2) := nat_array(v(n to n + 1));
    assert digits_of(w) = 349 report "assigned slice" severity failure;
    u(n downto 0) := unsigned(s(7 downto 7 - n));
    assert u = x"bb" report "assigned vector slice" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
