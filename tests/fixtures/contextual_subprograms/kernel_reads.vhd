-- SPDX-License-Identifier: Apache-2.0
--
-- Contextual programs reading their signal formals in the static kernel
-- (REPLAN R3 step 4a): 96-bit vectors, nine-valued std_logic (a 'U' and 'H'
-- elements), a slot passed on from one program to two others (both ->
-- highs, unknowns), and a resolved signal of two drivers (l3), whose kernel
-- slot differs from the representative's: its activations run generically
-- (6 of 22). Reports verified on nvc 1.23.1 and Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package kr is
  function ones(signal s : in bit_vector) return natural;
  function highs(signal s : in std_logic_vector) return natural;
  function unknowns(signal s : in std_logic_vector) return natural;
  procedure both(signal s : in std_logic_vector; variable h, u : out natural);
end package;
package body kr is
  function ones(signal s : in bit_vector) return natural is
    variable n : natural := 0;
  begin
    for i in s'range loop
      if s(i) = '1' then n := n + 1; end if;
    end loop;
    return n;
  end function;
  function highs(signal s : in std_logic_vector) return natural is
    variable n : natural := 0;
  begin
    for i in s'range loop
      if s(i) = '1' or s(i) = 'H' then n := n + 1; end if;
    end loop;
    return n;
  end function;
  function unknowns(signal s : in std_logic_vector) return natural is
    variable n : natural := 0;
  begin
    for i in s'range loop
      if s(i) = 'U' then n := n + 1; end if;
    end loop;
    return n;
  end function;
  procedure both(signal s : in std_logic_vector; variable h, u : out natural) is
  begin
    h := highs(s);
    u := unknowns(s);
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.kr.all;
entity tb is end entity;
architecture a of tb is
  signal w1 : bit_vector(95 downto 0) := (others => '0');
  signal w2 : bit_vector(95 downto 0) := (others => '1');
  signal l1 : std_logic_vector(7 downto 0);
  signal l2 : std_logic_vector(7 downto 0) := "HL1U0101";
  signal l3 : std_logic_vector(7 downto 0);
begin
  d1 : l3 <= "ZZZZ1111" after 1 ns;
  d2 : l3 <= "1H0ZZZZZ" after 1 ns;
  stim : process
  begin
    wait for 1 ns;
    w1(70) <= '1'; w1(3) <= '1'; w1(95) <= '1';
    w2(64) <= '0';
    l1 <= "1H0U1111";
    l2 <= "UUUUHHHH";
    wait;
  end process;
  p1 : process
    variable h, u : natural;
  begin
    report "ctx o1=" & integer'image(ones(w1));
    report "ctx o2=" & integer'image(ones(w2));
    both(l1, h, u); report "ctx a1=" & integer'image(h) & integer'image(u);
    both(l2, h, u); report "ctx a2=" & integer'image(h) & integer'image(u);
    both(l3, h, u); report "ctx a3=" & integer'image(h) & integer'image(u);
    wait for 2 ns;
    report "ctx p1=" & integer'image(ones(w1));
    report "ctx p2=" & integer'image(ones(w2));
    both(l1, h, u); report "ctx b1=" & integer'image(h) & integer'image(u);
    both(l2, h, u); report "ctx b2=" & integer'image(h) & integer'image(u);
    both(l3, h, u); report "ctx b3=" & integer'image(h) & integer'image(u);
    wait;
  end process;
end architecture;
