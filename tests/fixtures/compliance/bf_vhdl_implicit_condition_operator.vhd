-- fsim: top=bf_vhdl_implicit_condition_operator std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The condition of a conditional assignment is converted by "??" when it is no BOOLEAN (IEEE 1076-2008 9.2.9, 10.5.3,
-- 10.6.3).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_implicit_condition_operator is end entity;
architecture sim of bf_vhdl_implicit_condition_operator is
  signal o : integer;
  signal c : std_logic := 'X';
begin
  o <= 1 when c else 0;
  process
    variable s : std_logic;
    variable v : integer;
  begin
    for level in std_logic loop
      s := level;
      v := 1 when s else 0;
      assert (v = 1) = (level = '1' or level = 'H') report std_logic'image(level) severity failure;
      v := 1 when s else 2 when not s else 3;
      case level is
        when '1' | 'H' => assert v = 1 severity failure;
        when '0' | 'L' => assert v = 2 severity failure;
        when others => assert v = 3 report std_logic'image(level) severity failure;
      end case;
      c <= level;
      wait for 1 ns;
      assert (o = 1) = (level = '1' or level = 'H') report std_logic'image(level) severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
