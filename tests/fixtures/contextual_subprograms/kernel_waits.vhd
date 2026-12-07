-- SPDX-License-Identifier: Apache-2.0
--
-- Contextual programs waiting on their signal formals (REPLAN R3 step 4c,
-- IEEE 1076-2008 10.2): each activation's thread waits on its actual (a
-- whole signal or a record element), with and without a timeout. Reports
-- verified on nvc 1.23.1 and Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package kw is
  type pair is record
    x : std_logic_vector(7 downto 0);
    y : std_logic_vector(7 downto 0);
  end record;
  procedure count_changes(signal s : in std_logic_vector; constant n : in natural;
                          variable ones : inout natural);
  procedure count_timed(signal s : in std_logic_vector; constant n : in natural;
                        variable hits, misses : inout natural);
end package;
package body kw is
  procedure count_changes(signal s : in std_logic_vector; constant n : in natural;
                          variable ones : inout natural) is
  begin
    for k in 1 to n loop
      wait on s;
      for i in s'range loop
        if s(i) = '1' then ones := ones + 1; end if;
      end loop;
    end loop;
  end procedure;
  procedure count_timed(signal s : in std_logic_vector; constant n : in natural;
                        variable hits, misses : inout natural) is
  begin
    for k in 1 to n loop
      wait on s for 7 ns;
      if s'event then hits := hits + 1; else misses := misses + 1; end if;
    end loop;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.kw.all;
entity tb is end entity;
architecture a of tb is
  signal a : std_logic_vector(7 downto 0) := x"01";
  signal b : std_logic_vector(7 downto 0) := x"80";
  signal r : pair := (x"00", x"00");
  signal clk : std_logic := '0';
begin
  clk <= not clk after 5 ns when now < 50 us else clk;
  stim : process (clk)
  begin
    if rising_edge(clk) then
      a <= a(6 downto 0) & a(7);
      r.y <= r.y xor x"11";
    end if;
    if falling_edge(clk) then
      b <= b(0) & b(7 downto 1);
      if now < 25 us then r.x <= r.x xor x"03"; end if;
    end if;
  end process;
  pa : process
    variable ones : natural := 0;
  begin
    count_changes(a, 4000, ones);
    report "ctx pa=" & integer'image(ones);
    wait;
  end process;
  pb : process
    variable ones : natural := 0;
  begin
    count_changes(b, 3000, ones);
    report "ctx pb=" & integer'image(ones);
    wait;
  end process;
  px : process
    variable ones : natural := 0;
  begin
    count_changes(r.x, 2000, ones);
    report "ctx px=" & integer'image(ones);
    report "ctx pxt=" & integer'image(now / 1 ns);
    wait;
  end process;
  pt : process
    variable hits, misses : natural := 0;
  begin
    count_timed(r.x, 5000, hits, misses);
    report "ctx th=" & integer'image(hits);
    report "ctx tm=" & integer'image(misses);
    wait;
  end process;
end architecture;
