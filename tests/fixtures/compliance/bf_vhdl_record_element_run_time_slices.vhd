-- fsim: top=bf_vhdl_record_element_run_time_slices std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice with run-time bounds of a record's element (IEEE 1076-2008 8.3, 8.5): an array of constrained rows, and an
-- element the record type leaves open in a signal formal, whose range the actual gives (5.3.3).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_record_element_run_time_slices is end entity;
architecture sim of bf_vhdl_record_element_run_time_slices is
  type bytes is array (natural range <>) of std_logic_vector;
  type command is record data : bytes(0 to 7)(7 downto 0); count : natural; end record;
  type stream is record data, user : std_logic_vector; valid : std_logic; end record;
  signal s : stream(data(15 downto 0), user(1 downto 0));
  procedure load(variable c : inout command; constant d : in bytes) is
    constant size : natural := d(d'low)'length / 8;
    variable normalized : bytes(0 to d'length * size - 1)(7 downto 0);
  begin
    for i in normalized'range loop
      normalized(i) := std_logic_vector(to_unsigned(i + 16, 8));
    end loop;
    c.data(0 to normalized'high) := normalized;
    c.data(normalized'length to normalized'length + 1) := (others => x"ee");
    c.count := normalized'length;
    normalized := c.data(1 to normalized'length);
    assert normalized(0) = x"11" and normalized(normalized'high) = x"ee" severity failure;
  end procedure;
  procedure send(signal t : inout stream) is
    variable byte : natural := 0;
  begin
    for b in 0 to 1 loop
      t.data(7 + 8 * byte downto 8 * byte) <= std_logic_vector(to_unsigned(b + 5, 8));
      byte := byte + 1;
    end loop;
    t.user(byte - 1 downto byte - 2) <= "10";
    wait for 1 ns;
    assert t.data = x"0605" and t.user = "10" severity failure;
    assert t.data(7 + 8 * (byte - 1) downto 8 * (byte - 1)) = x"06" severity failure;
  end procedure;
begin
  process
    constant words : bytes(0 to 1)(15 downto 0) := (x"1234", x"5678");
    variable c : command := (data => (others => x"00"), count => 0);
  begin
    load(c, words);
    assert c.count = 4 severity failure;
    assert c.data(0) = x"10" and c.data(3) = x"13" and c.data(4) = x"ee" and c.data(5) = x"ee" severity failure;
    assert c.data(6) = x"00" and c.data(7) = x"00" severity failure;
    send(s);
    report "PASS";
    wait;
  end process;
end architecture;
