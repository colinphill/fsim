-- fsim: top=bf_vhdl_update_program_results(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.7.3.2, 14.7.3.3, 6.5.7.1: the update phase takes a
-- resolution function's result, a port conversion's result and a formal's
-- driving value from the program that computed it, also once its runs have
-- made that program worth compiling (KF-1219-12: two-state code kept the
-- result on its own stack, so signals kept stale values).
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_update_program_results_pkg is
  type level is (low, mid, high);
  type levels is array (natural range <>) of level;
  function highest(v : levels) return level;
  subtype resolved_level is highest level;
  function inverted(v : bit_vector) return std_logic_vector;
end package;

package body bf_vhdl_update_program_results_pkg is
  function highest(v : levels) return level is
    variable top : level := low;
  begin
    for i in v'range loop
      if v(i) > top then
        top := v(i);
      end if;
    end loop;
    return top;
  end function;

  function inverted(v : bit_vector) return std_logic_vector is
  begin
    return to_stdlogicvector(not v);
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_update_program_results_source is
  port (go : in std_logic;
        y : out std_logic_vector(1 downto 0);
        b : out bit_vector(1 downto 0));
end entity;

architecture rtl of bf_vhdl_update_program_results_source is
begin
  y <= "10" when go = '1' else "01";
  b <= "10" when go = '1' else "01";
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_update_program_results_pkg.all;

entity bf_vhdl_update_program_results is
end entity;

architecture sim of bf_vhdl_update_program_results is
  signal go : std_logic := '0';
  signal r, c : std_logic_vector(3 downto 0);
  signal s : resolved_level := low;
  signal p, q : level := low;
begin
  u : entity work.bf_vhdl_update_program_results_source
    port map (go => go, y => r(1 downto 0), inverted(b) => c(2 downto 1));
  r(1) <= 'Z';
  r(0) <= '1';
  r(3 downto 2) <= "10";
  c(2) <= 'Z';
  c(1) <= 'Z';
  c(3) <= '1';
  c(0) <= '0';
  s <= p;
  s <= q;

  check : process
    variable bad_r, bad_c, bad_s, events : natural := 0;
    variable want : level;
  begin
    wait for 1 ns;
    for i in 1 to 3000 loop
      go <= not go;
      p <= level'val(i mod 3);
      q <= level'val((i / 3) mod 3);
      wait for 0 ns;
      wait for 0 ns;
      if s'event then
        events := events + 1;
      end if;
      want := p;
      if q > p then
        want := q;
      end if;
      if s /= want then
        bad_s := bad_s + 1;
      end if;
      if not r'event or (go = '1' and r /= "101X") or (go = '0' and r /= "1001") then
        bad_r := bad_r + 1;
      end if;
      if not c'event or (go = '1' and c /= "1010") or (go = '0' and c /= "1100") then
        bad_c := bad_c + 1;
      end if;
      wait for 1 ns;
    end loop;
    report "stale element " & integer'image(bad_r) & " conversion " & integer'image(bad_c)
      & " resolution " & integer'image(bad_s) & " events " & integer'image(events);
    assert bad_r = 0 and bad_c = 0 and bad_s = 0 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
