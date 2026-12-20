-- fsim: top=bf_vhdl_force_resolved_signals std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A force or release involves no driver (IEEE 1076-2019 10.5.2.1 NOTE 1), so
-- a process that only forces a resolved signal is no source of it: the signal
-- keeps the value its drivers resolve to before the force, beside a forced
-- element, and after the release (14.7.3.2, 14.7.3.3).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_force_resolved_leaf is
  port (q : out std_logic_vector(3 downto 0));
end entity;

architecture a of bf_vhdl_force_resolved_leaf is
  signal s : std_logic_vector(3 downto 0);
begin
  s <= "0011";
  q <= s;
  -- The default mode of an OUT port's force is OUT (10.5.2.1).
  process
  begin
    wait for 12 ns;
    q <= force "1100";
    wait for 2 ns;
    q <= release;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_force_resolved_signals is
end entity;

architecture a of bf_vhdl_force_resolved_signals is
  type int_vector is array (natural range <>) of integer;
  function total(v : int_vector) return integer is
    variable s : integer := 0;
  begin
    for i in v'range loop
      s := s + v(i);
    end loop;
    return s;
  end function;
  signal w : std_logic_vector(3 downto 0);
  signal b : std_logic;
  signal two : std_logic_vector(3 downto 0);
  signal undriven : std_logic_vector(3 downto 0) := "0110";
  signal o : std_logic;
  signal n : total integer := 1;
  signal q : std_logic_vector(3 downto 0);
begin
  w <= "1001", "0110" after 4 ns;
  b <= '1';
  two <= "01ZZ";
  two <= "ZZ10";
  o <= '0';
  n <= 3;
  n <= 4;
  u : entity work.bf_vhdl_force_resolved_leaf port map (q => q);

  forcing : process
  begin
    wait for 1 ns;
    w <= force "1100";
    b <= force '0';
    two(3) <= force '1';
    undriven <= force "1111";
    n <= force 9;
    wait for 1 ns;
    assert w = "1100" and b = '0' and two = "1110" and undriven = "1111"
        and n = 9
      report "forced " & to_string(w) & to_string(b) & to_string(two)
        & to_string(undriven) & integer'image(n) severity failure;
    w <= release;
    b <= release;
    two <= release;
    undriven <= release;
    n <= release;
    wait for 1 ns;
    assert w = "1001" and b = '1' and two = "0110" and undriven = "0110"
        and n = 7
      report "released " & to_string(w) & to_string(b) & to_string(two)
        & to_string(undriven) & integer'image(n) severity failure;
    -- The driver changes while two elements are forced.
    w(1 downto 0) <= force "11";
    wait for 500 ps;
    assert w = "1011" report "part " & to_string(w) severity failure;
    wait for 1 ns;
    assert w = "0111" report "part, changed " & to_string(w) severity failure;
    w(0) <= release;
    wait for 500 ps;
    assert w = "0110" report "one released " & to_string(w) severity failure;
    w(1) <= release;
    wait for 1 ns;
    assert w = "0110" report "both released " & to_string(w) severity failure;
    -- A driving-value force, with an effective-value force over it.
    o <= force out '1';
    undriven <= force out "0001";
    n <= force out 8;
    wait for 1 ns;
    assert o = '1' and undriven = "0001" and n = 8
      report "out " & to_string(o) & to_string(undriven)
        & integer'image(n) severity failure;
    o <= force in 'L';
    wait for 1 ns;
    assert o = 'L' report "in " & to_string(o) severity failure;
    o <= release in;
    wait for 1 ns;
    assert o = '1' report "in released " & to_string(o) severity failure;
    undriven <= release out;
    n <= release out;
    wait for 1 ns;
    assert o = '1' and undriven = "0110" and n = 7
      report "out released " & to_string(undriven) & integer'image(n)
      severity failure;
    wait;
  end process;

  -- Another process releases the driving value.
  releasing : process
  begin
    wait for 11 ns;
    o <= release out;
    wait for 500 ps;
    assert o = '0' report "o " & to_string(o) severity failure;
    assert q = "0011" report "q " & to_string(q) severity failure;
    wait for 1 ns;
    assert q = "1100" report "q forced " & to_string(q) severity failure;
    wait for 2 ns;
    assert q = "0011" report "q released " & to_string(q) severity failure;
    report "PASS";
    wait;
  end process;

  -- A process that forces nothing reads the resolved values.
  reading : process
  begin
    wait for 500 ps;
    assert w = "1001" and b = '1' and two = "0110" and o = '0' and n = 7
      report "before " & to_string(w) & to_string(b) & to_string(two)
        & to_string(o) & integer'image(n) severity failure;
    wait;
  end process;
end architecture;
