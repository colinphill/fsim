-- fsim: top=bf_lean_wide_copies(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Subprogram programs with wide formals and results (IEEE 1076-2008
-- 4.2.2.1, 4.2.2.2): 100-element std_logic_vector values (with 'U', 'X',
-- 'Z' and weak elements) and 200-element bit_vector values copied in and out
-- of every call, many calls.
library ieee;
use ieee.std_logic_1164.all;

package bf_lean_wide_copies_pkg is
  function mix(x : bit_vector(199 downto 0); k : natural) return bit_vector;
  procedure blend(a : in std_logic_vector(99 downto 0);
                  b : inout std_logic_vector(99 downto 0); k : natural);
end package;

package body bf_lean_wide_copies_pkg is
  function mix(x : bit_vector(199 downto 0); k : natural) return bit_vector is
    variable r : bit_vector(199 downto 0);
  begin
    r := x(198 downto 0) & x(199);
    r((k * 3) mod 197) := not r((k * 3) mod 197);
    return r;
  end function;

  procedure blend(a : in std_logic_vector(99 downto 0);
                  b : inout std_logic_vector(99 downto 0); k : natural) is
  begin
    b(k mod 100) := a((k * 7) mod 100);
    b((k + 50) mod 100) := 'W';
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_lean_wide_copies_pkg.all;

entity bf_lean_wide_copies is
end entity;

architecture sim of bf_lean_wide_copies is
  signal start : bit := '0';
begin
  start <= '1' after 1 ns;
  process
    variable x : bit_vector(199 downto 0) := (others => '0');
    variable a : std_logic_vector(99 downto 0);
    variable b : std_logic_vector(99 downto 0) := (others => '0');
    variable ones, us, ws : natural := 0;
  begin
    wait until start = '1';
    for i in 0 to 99 loop
      case i mod 5 is
        when 0 => a(i) := 'U';
        when 1 => a(i) := '1';
        when 2 => a(i) := 'X';
        when 3 => a(i) := 'Z';
        when others => a(i) := 'L';
      end case;
    end loop;
    for k in 0 to 2999 loop
      x := mix(x, k);
      blend(a, b, k);
    end loop;
    for i in 0 to 199 loop
      if x(i) = '1' then
        ones := ones + 1;
      end if;
    end loop;
    for i in 0 to 99 loop
      if b(i) = 'U' then
        us := us + 1;
      elsif b(i) = 'W' then
        ws := ws + 1;
      end if;
    end loop;
    report "ones=" & integer'image(ones) & " us=" & integer'image(us)
      & " ws=" & integer'image(ws) & " b0=" & std_logic'image(b(0))
      & " b17=" & std_logic'image(b(17));
    -- (nvc and xsim: ones=158 us=10 ws=50 b0='W' b17='W'.)
    assert ones = 158 and us = 10 and ws = 50 and b(0) = 'W' and b(17) = 'W'
      report "wrong wide copies" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
