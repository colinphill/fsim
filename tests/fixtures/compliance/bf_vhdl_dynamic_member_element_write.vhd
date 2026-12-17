-- fsim: top=bf_vhdl_dynamic_member_element_write(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 10.5.2.1, 10.6.2.1: an indexed name of a record
-- element of an array element, both indices known only at run time
-- (`rs(k).v(j + 1)`), denotes that one element of the field: a variable and
-- a signal assignment write it and leave the rest of the field.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_dynamic_member_element_write is
end entity;

architecture sim of bf_vhdl_dynamic_member_element_write is
  type rec is record
    a : integer;
    v : std_logic_vector(9 downto 0);
  end record;
  type rarr is array (natural range <>) of rec;
  signal ss : rarr(3 to 12) := (others => (0, "0000000000"));
begin
  process
    variable rs : rarr(3 to 12) := (others => (0, "0000000001"));
    variable j : integer := 1;
    variable k : integer := 6;
  begin
    rs(k).v(j + 1) := '1';
    rs(3 + j + 3).v(2) := '1';
    rs(3 + j + 4).v(j + 1) := '1';
    rs(9).v(j + 1) := '1';
    assert rs(6).v = "0000000101" and rs(7).v = "0000000101"
      and rs(8).v = "0000000101" and rs(9).v = "0000000101"
      and rs(10).v = "0000000001"
      report "variable: " & to_string(rs(6).v) & " " & to_string(rs(8).v) severity failure;
    ss(k).v(j + 1) <= '1';
    ss(k + 1).v(j + 3) <= '1';
    wait for 1 ns;
    assert ss(6).v = "0000000100" and ss(7).v = "0000010000" and ss(8).v = "0000000000"
      report "signal: " & to_string(ss(6).v) & " " & to_string(ss(7).v) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
