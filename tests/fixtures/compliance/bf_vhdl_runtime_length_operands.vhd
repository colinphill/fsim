-- fsim: top=bf_vhdl_runtime_length_operands std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Function results whose length only their evaluation gives as operands of NUMERIC_STD, and rows sized by a signal
-- formal (IEEE 1076-2008 4.2.1, 4.2.2.3, 5.3.2.2, 9.3.5, 16.8.5).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_runtime_length_operands is end entity;
architecture sim of bf_vhdl_runtime_length_operands is
  type rows is array (natural range <>) of std_logic_vector;
  function value(n, size : natural) return unsigned is
  begin
    return to_unsigned(n, size);
  end function;
  signal s : std_logic_vector(7 downto 0) := x"a5";
  signal t : std_logic_vector(3 downto 0) := "0110";
  procedure sample(signal v : in std_logic_vector; result : out std_logic_vector; parity : out std_logic) is
    variable history : rows(0 to 1)(v'range) := (others => (v'range => '0'));
    variable last : std_logic_vector(v'length - 1 downto 0);
  begin
    history(1) := v;
    history(0) := not v;
    last := history(0) xor history(1);
    parity := xor history(1);
    result := history(1);
    assert last = (last'range => '1') severity failure;
  end procedure;
begin
  process
    variable size : natural := 3;
    variable u : unsigned(7 downto 0);
    variable r8 : std_logic_vector(7 downto 0);
    variable r4 : std_logic_vector(3 downto 0);
    variable p : std_logic;
  begin
    size := size + 1;
    u := resize(value(5, size), 8);
    assert u = 5 and to_integer(value(9, size)) = 9 severity failure;
    u := resize(value(5, size) + 1, 8);
    assert u = 6 severity failure;
    assert to_integer(value(7, size) + value(3, size + 1)) = 10 severity failure;
    assert resize(unsigned'(value(3, size)), 6) = "000011" severity failure;
    assert to_integer(unsigned'(value(12, size))) = 12 and value(5, size) > 4 severity failure;
    assert resize(value(2, size) & value(1, size), 10) = "0000100001" severity failure;
    wait for 1 ns;
    sample(s, r8, p);
    assert r8 = x"a5" and p = '0' severity failure;
    sample(t, r4, p);
    assert r4 = "0110" and p = '0' severity failure;
    s <= x"01";
    wait for 1 ns;
    sample(s, r8, p);
    assert r8 = x"01" and p = '1' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
