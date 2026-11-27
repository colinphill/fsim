-- fsim: top=vhdl_array_length_matching(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 14.4.2.5: array values of the target's
-- length (string and bit-string literals, objects of another direction, a
-- slice whose bounds are known only at run time) are assigned and used as
-- initial values element by element, left to right. The negative cases are
-- the vhdl_array_length_* elaboration-error fixtures. Verified on Vivado
-- xsim 2025.2.1 (PASS).
library ieee; use ieee.std_logic_1164.all;
entity vhdl_array_length_matching is
end entity;

architecture sim of vhdl_array_length_matching is
  signal s : bit_vector(3 downto 0) := "0101";
  signal h : bit_vector(3 downto 0) := x"A";
  constant c : bit_vector(3 downto 0) := "1010";
  signal l : std_logic_vector(3 downto 0) := "01ZX";
begin
  p : process is
    variable v : bit_vector(3 downto 0) := "0011";
    variable w : bit_vector(0 to 3) := "1100";
    variable wide : bit_vector(7 downto 0) := x"A5";
    variable hi : natural;
    variable lv : std_logic_vector(3 downto 0);
  begin
    assert v = "0011" report "variable initializer" severity failure;
    assert s = "0101" report "signal default" severity failure;
    assert h = "1010" report "bit-string signal default" severity failure;
    assert c = "1010" report "constant" severity failure;
    assert l = "01ZX" report "std_logic_vector default" severity failure;
    v := w;
    assert v = "1100" report "object of the same length" severity failure;
    v := x"9";
    assert v = "1001" report "bit-string literal" severity failure;
    lv := "1X0Z";
    assert lv = "1X0Z" report "std_logic_vector literal" severity failure;
    hi := 5 + now / 1 ns;
    v := wide(hi downto 2);
    assert v = "1001" report "slice of run-time bounds" severity failure;
    s <= "1110";
    wait for 0 ns;
    assert s = "1110" report "signal assignment" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
