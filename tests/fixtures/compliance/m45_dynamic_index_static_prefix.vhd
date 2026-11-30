-- fsim: top=m45_dynamic_index_static_prefix(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.7.2 and 8.1: a signal assignment statement drives the
-- longest static prefix of its target. The target s(3 downto 0)(i), indexed
-- by a signal, has the longest static prefix s(3 downto 0): its process has
-- drivers for those elements only, so another process may drive s(7 downto
-- 4) of an unresolved bit_vector (F-K-V32: no multiple-driver error), and a
-- resolved std_logic_vector resolves each element from the processes that
-- drive it (14.7.3.2): the 'U' defaults of the indexed process do not reach
-- s(7 downto 4). Also an ascending range and a slice of a vector array whose
-- element is selected at run time. Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity m45_dynamic_index_static_prefix is
end entity m45_dynamic_index_static_prefix;

architecture t of m45_dynamic_index_static_prefix is
  type memory is array (0 to 3) of std_logic_vector(7 downto 0);
  signal b : bit_vector(7 downto 0);
  signal s : std_logic_vector(7 downto 0);
  signal a : bit_vector(0 to 7);
  signal m : memory;
  signal i : integer := 0;
  signal j : integer := 6;
  signal k : integer := 2;
begin
  bit_low : process begin b(3 downto 0)(i) <= '1'; wait; end process;
  bit_high : process begin b(7 downto 4) <= "1010"; wait; end process;
  logic_low : process (i) begin s(3 downto 0)(i) <= '1'; end process;
  logic_high : process begin s(7 downto 4) <= "1010"; wait; end process;
  up_high : process (j) begin a(4 to 7)(j) <= '1'; end process;
  up_low : process begin a(0 to 3) <= "0110"; wait; end process;
  middle : process (k) begin m(1 to 2)(k) <= x"A5"; end process;
  last : process begin m(3) <= x"3C"; wait; end process;
  first : process begin m(0) <= x"0F"; wait; end process;

  check : process
    variable failures : natural := 0;
  begin
    wait for 1 ns;
    if b /= "10100001" then
      report "b = " & to_string(b) & ", expected 10100001" severity error;
      failures := failures + 1;
    end if;
    if s /= "1010UUU1" then
      report "s = " & to_string(s) & ", expected 1010UUU1" severity error;
      failures := failures + 1;
    end if;
    if a /= "01100010" then
      report "a = " & to_string(a) & ", expected 01100010" severity error;
      failures := failures + 1;
    end if;
    if m(0) /= x"0F" or m(1) /= "UUUUUUUU" or m(2) /= x"A5"
      or m(3) /= x"3C" then
      report "m = " & to_string(m(0)) & " " & to_string(m(1)) & " "
        & to_string(m(2)) & " " & to_string(m(3)) severity error;
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture t;
