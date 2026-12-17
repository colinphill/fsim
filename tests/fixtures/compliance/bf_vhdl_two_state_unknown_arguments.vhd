-- fsim: top=bf_vhdl_two_state_unknown_arguments(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 14.6: every call passes its actual's value,
-- 'U' and 'X' included. Small functions and procedures are first called
-- many times with known arguments, then with 'U' and 'X' ones: each such
-- call must see the unknown value (audit r26 F1: after known calls, a
-- 'U' or 'X' argument was read as '0' or '1'). An inout formal written
-- on one path only keeps its unknown value on the other, through a shared
-- program and through a copy specialized on a constant argument.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_two_state_unknown_arguments is
end entity;

architecture sim of bf_vhdl_two_state_unknown_arguments is
  function pick(a : std_logic; n : integer) return integer is
  begin
    if a = '1' then
      return n + 1;
    else
      return n - 1;
    end if;
  end function;

  function mux(s : std_logic; a, b : integer) return integer is
  begin
    case s is
      when '0' => return a;
      when '1' => return b;
      when others => return -1;
    end case;
  end function;

  function toi(a : unsigned(7 downto 0)) return integer is
  begin
    return to_integer(a) + 1;
  end function;

  function fib(n : integer; s : std_logic) return integer is
  begin
    if n < 2 then
      if s = '1' then
        return 1;
      else
        return 0;
      end if;
    end if;
    return fib(n - 1, s) + fib(n - 2, s);
  end function;

  procedure set_if(x : inout std_logic; c : boolean; k : integer; n : inout integer) is
  begin
    if c then
      x := '1';
    end if;
    n := n + k;
  end procedure;

  signal r : std_logic;
  signal clk : std_logic := '0';
begin
  r <= '0';
  r <= clk; -- 'X' once clk is '1'

  process
    variable acc, n : integer := 0;
    variable u : std_logic;
    variable one : std_logic := '1';
    variable xv : std_logic;
    variable k8 : unsigned(7 downto 0) := x"05";
    variable u8 : unsigned(7 downto 0);
    variable ok : boolean := true;
    procedure expect(tag : string; got, want : integer) is
    begin
      report tag & " " & integer'image(got);
      if got /= want then
        report tag & ": got " & integer'image(got) & ", expected " & integer'image(want)
          severity error;
        ok := false;
      end if;
    end procedure;
    procedure expect_sl(tag : string; got, want : std_logic) is
    begin
      report tag & " " & std_logic'image(got);
      if got /= want then
        report tag & ": got " & std_logic'image(got) & ", expected " & std_logic'image(want)
          severity error;
        ok := false;
      end if;
    end procedure;
  begin
    for i in 1 to 20000 loop
      acc := pick(one, acc) + mux(one, 0, 1) + toi(k8) - 7;
      xv := '0';
      set_if(xv, i mod 2 = 0, 1, n);
      set_if(xv, true, 2, n);
    end loop;
    acc := acc + fib(12, one);
    expect("warm", acc, 20233);
    clk <= '1';
    wait for 1 ns;
    expect("pick U", pick(u, 10), 9);
    expect("pick X", pick(r, 10), 9);
    expect("pick 1", pick(one, 10), 11);
    expect("mux U", mux(u, 0, 1), -1);
    expect("mux X", mux(r, 0, 1), -1);
    expect("mux 1", mux(one, 0, 1), 1);
    expect("toi U", toi(u8), 1);
    expect("toi 5", toi(k8), 6);
    expect("fib U", fib(10, u), 0);
    expect("fib 1", fib(10, one), 89);
    xv := 'X';
    set_if(xv, false, 1, n);
    expect_sl("set_if X shared", xv, 'X');
    xv := 'U';
    set_if(xv, n < 0, 2, n);
    expect_sl("set_if U shared", xv, 'U');
    xv := r;
    set_if(xv, false, 2, n);
    expect_sl("set_if X copy", xv, 'X');
    expect("n", n, 60005);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
