-- fsim: top=vhdl_weak_constant_compares_20261209(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.3, 16.7: a design in which no signal or variable ever
-- holds 'H', 'L', 'W' or '-' still compares strong values with those
-- literals exactly ('1' = 'H' is FALSE, '1' /= 'L' is TRUE, ?= treats 'H'
-- as '1'), and the logical operators read them through the std_logic tables
-- ('H' and '1' = '1', 'L' or '0' = '0', 'W' xor '1' = 'X'). The literals are
-- only compared or operated on, so they put no weak element into the design
-- (the static kernel then runs it without weak masks; the comparing
-- process keeps its own). rising_edge accepts 'H' as '1' only through
-- To_X01, never seen here.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_weak_constant_compares_20261209 is
end entity;

architecture sim of vhdl_weak_constant_compares_20261209 is
  signal s : std_logic := '0';
  signal v : std_logic_vector(3 downto 0) := "0000";
  signal edges : natural := 0;
begin
  drive : process
  begin
    for i in 1 to 8 loop
      wait for 5 ns;
      s <= not s;
      v <= std_logic_vector'(v(2 downto 0) & not v(3));
    end loop;
    wait;
  end process;

  count : process (s)
  begin
    if rising_edge(s) then
      edges <= edges + 1;
    end if;
  end process;

  check : process
    variable ones, highs, lows, matches : natural := 0;
  begin
    for i in 1 to 8 loop
      wait on s;
      if s = 'H' then
        highs := highs + 1;
      end if;
      if s = 'L' then
        lows := lows + 1;
      end if;
      if s = '1' then
        ones := ones + 1;
      end if;
      if (s ?= 'H') = '1' then
        matches := matches + 1;
      end if;
      assert (s and 'H') = s report "FAIL: s and 'H'" severity failure;
      assert (s or 'L') = s report "FAIL: s or 'L'" severity failure;
      assert (s xor 'W') = 'X' report "FAIL: s xor 'W'" severity failure;
      assert v /= "HLHL" report "FAIL: v = HLHL" severity failure;
      assert v /= "----" report "FAIL: v = ----" severity failure;
    end loop;
    assert highs = 0 report "FAIL: highs " & integer'image(highs) severity failure;
    assert lows = 0 report "FAIL: lows " & integer'image(lows) severity failure;
    assert ones = 4 report "FAIL: ones " & integer'image(ones) severity failure;
    assert matches = 4 report "FAIL: matches " & integer'image(matches) severity failure;
    wait for 1 ns;
    assert edges = 4 report "FAIL: edges " & integer'image(edges) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
