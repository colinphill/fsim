-- fsim: top=bf_vhdl_rows_call_results std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.1, 5.3.2.2, 10.6.2.1: a function whose result is an array of unconstrained arrays returns a local
-- whose length only run time gives; locals of static and open rows take it, and each other, by position.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_rows_call_results is
end entity;

architecture sim of bf_vhdl_rows_call_results is
  type rows is array (natural range <>) of std_logic_vector;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & ", expected " & want severity failure;
  end procedure;

  function text(a : rows) return string is
    variable r : string(1 to a'length * 2);
    variable n : natural := 0;
  begin
    for i in a'range loop
      r(n * 2 + 1 to n * 2 + 2) := to_hstring(a(i));
      n := n + 1;
    end loop;
    return r;
  end function;

  function bytes(a : rows) return rows is
    constant ratio : natural := a(a'low)'length / 8;
    variable r : rows(0 to a'length * ratio - 1)(7 downto 0);
    variable word : std_logic_vector(a(a'low)'length - 1 downto 0);
  begin
    for i in 0 to a'length - 1 loop
      word := a(a'low + i);
      for j in 0 to ratio - 1 loop
        r(i * ratio + j) := word(8 * j + 7 downto 8 * j);
      end loop;
    end loop;
    return r;
  end function;

  procedure use_bytes(constant a : in rows; constant want : in string) is
    variable v : rows(0 to a'length * a(a'low)'length / 8 - 1)(7 downto 0);
    variable w : rows(v'length downto 1)(7 downto 0);
  begin
    v := bytes(a);
    check(text(v), want);
    w := v;
    check(text(w), want);
    w := bytes(a);
    check(to_hstring(w(w'high)), want(want'left to want'left + 1));
    check(text(w), want);
  end procedure;
begin
  process
  begin
    for pass in 1 to 2 loop
      use_bytes((0 => x"1234", 1 => x"abcd"), "3412CDAB");
      use_bytes((0 => x"12"), "12");
      use_bytes((5 => x"123456", 6 => x"789abc", 7 => x"def012"), "563412BC9A7812F0DE");
      wait for 1 ns;
    end loop;
    report "ACCEPTED";
    wait;
  end process;
end architecture;
