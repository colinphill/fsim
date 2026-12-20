-- fsim: top=bf_vhdl_local_rows_from_formals std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 9.3.3.3, 10.6.2.1: a local array of arrays whose element index range comes from a formal
-- takes aggregates of whole rows, as its initial value and by assignment, for each call's own ranges.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_local_rows_from_formals is
end entity;

architecture sim of bf_vhdl_local_rows_from_formals is
  type rows is array (natural range <>) of std_logic_vector;
  type lists is array (natural range <>) of integer_vector;
  signal s : std_logic_vector(2 downto 0) := "010";

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & ", expected " & want severity failure;
  end procedure;

  procedure filled(constant a : in std_logic_vector; constant m : in natural; constant want : in string) is
    variable v : rows(0 to m)(a'range) := (others => a);
  begin
    check(integer'image(v'length) & to_string(v(0)) & to_string(v(m)), want);
    v(m)(a'left) := '-';
    check(to_string(v(0)(a'left)) & to_string(v(m)(a'left)), to_string(a(a'left)) & "-");
    v := (others => a);
    check(to_string(v(m)), to_string(a));
  end procedure;

  procedure placed(constant a, b : in std_logic_vector; constant want : in string) is
    variable one : rows(0 to 0)(a'range) := (0 => a);
    variable v : rows(1 to 3)(a'range) := (a, b, a);
    variable w : rows(3 downto 1)(a'range) := (a, b, a);
  begin
    v := (2 => a, others => b);
    check(to_string(v(1)) & to_string(v(2)) & to_string(v(3)) & to_string(one(0)), want);
    v := (v(2), v(1), v(1));
    check(to_string(v(1)) & to_string(v(2)), to_string(a) & to_string(b));
    w := (3 => b, 2 => a, 1 => b);
    check(to_string(w(3)) & to_string(w(2)) & to_string(w(1)), to_string(b) & to_string(a) & to_string(b));
    v := (1 to 2 => a, 3 => b);
    check(to_string(v(1)) & to_string(v(2)) & to_string(v(3)), to_string(a) & to_string(a) & to_string(b));
  end procedure;

  procedure of_signal(signal x : in std_logic_vector; constant m : in natural) is
    variable v : rows(0 to m)(x'range) := (others => x);
    variable u : rows(0 to m)(x'range);
  begin
    v(1)(x'left) := '1';
    u(1) := x;
    check(to_string(v(0)) & to_string(v(1)) & to_string(u(1)) & to_string(u(0)), "010110010UUU");
  end procedure;

  procedure integers(constant values : in integer_vector; constant want : in integer) is
    variable v : lists(0 to 0)(values'range) := (0 => values);
  begin
    assert v(0)(values'right) = want and v(0)'length = values'length severity failure;
  end procedure;
begin
  process
  begin
    for pass in 1 to 2 loop
      filled("0101", 2, "301010101");
      filled("01", 4, "50101");
      placed("011", "100", "100011100011");
      placed("1", "0", "0101");
      of_signal(s, 2);
      integers((4, 5, 6), 6);
      integers((1 => 9), 9);
      wait for 1 ns;
    end loop;
    report "ACCEPTED";
    wait;
  end process;
end architecture;
