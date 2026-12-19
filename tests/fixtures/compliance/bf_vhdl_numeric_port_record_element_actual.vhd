-- fsim: top=bf_vhdl_numeric_port_record_element_actual(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A port of NUMERIC_STD's unconstrained UNSIGNED or SIGNED associated in
-- whole with an element of a record signal takes that element's index
-- range (IEEE 1076-2008 6.5.6.3, 6.5.7.1): its length, its bounds and the
-- whole value pass both ways.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_numeric_port_record_element_actual_leaf is
  port (
    i : in unsigned;
    o : out unsigned;
    si : in signed;
    so : out signed;
    lengths : out integer_vector(0 to 3));
end entity;

architecture sim of bf_vhdl_numeric_port_record_element_actual_leaf is
begin
  o <= i + 1;
  so <= -si;
  lengths <= (i'length, o'length, si'left, so'right);
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_numeric_port_record_element_actual is
end entity;

architecture sim of bf_vhdl_numeric_port_record_element_actual is
  type rec is record
    c : unsigned(4 downto 1);
    d : unsigned(4 downto 1);
    s : signed(5 downto 0);
    t : signed(5 downto 0);
  end record;
  signal r : rec := (c => "0110", d => (others => '0'), s => to_signed(-7, 6), t => (others => '0'));
  signal lengths : integer_vector(0 to 3);
begin
  leaf : entity work.bf_vhdl_numeric_port_record_element_actual_leaf
    port map (i => r.c, o => r.d, si => r.s, so => r.t, lengths => lengths);
  process
  begin
    wait for 1 ns;
    assert lengths = (4, 4, 5, 0)
      report "lengths: " & to_string(lengths(0)) & " " & to_string(lengths(1))
        & " " & to_string(lengths(2)) & " " & to_string(lengths(3))
      severity failure;
    assert r.d = "0111" report "r.d = " & to_string(r.d) severity failure;
    assert r.t = to_signed(7, 6) report "r.t = " & to_string(r.t) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
