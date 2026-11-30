-- fsim: top=m45_vhdl_constant_initializer_reports(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.1, 14.4.2.5, 10.3, 10.4: the value of a constant is
-- computed once, when its declaration is elaborated, and a report statement
-- or a failed assertion in a function that computes it (or an index bound)
-- reports then, as it would at run time; reads of the constant see that
-- value and do not run the function again (F-K-V183: fsim dropped these
-- reports, and re-ran a scalar constant's call for each read). Each
-- instance prints one note per constant and per bound, and the W = 4
-- instance its warning, as the .expected-errors file beside this fixture
-- lists (count-exact). Vivado xsim 2025.2.1 gives the same values (PASS)
-- but prints none of the initializers' reports, at xelab or at run time (a
-- deviation from 10.3, 10.4: the reports are part of the evaluation).
library ieee;
use ieee.std_logic_1164.all;

entity m45_vhdl_constant_initializer_reports_c is
  generic (W : natural := 8);
  port (o : out integer);
end entity;

architecture a of m45_vhdl_constant_initializer_reports_c is
  function make_mask(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '1');
  begin
    report "constant reports: make_mask ran" severity note;
    assert n /= 4 report "constant reports: make_mask n is four" severity warning;
    return r;
  end function;
  function twice(n : natural) return integer is
  begin
    report "constant reports: twice ran" severity note;
    return n * 2;
  end function;
  function last(n : natural) return natural is
  begin
    report "constant reports: last ran" severity note;
    return n - 1;
  end function;
  constant MASK : std_logic_vector(W - 1 downto 0) := make_mask(W);
  constant TWO_W : integer := twice(W);
  type arr_t is array (0 to last(W)) of bit;
  signal s : integer := TWO_W;
begin
  p1 : process
  begin
    assert MASK = (W - 1 downto 0 => '1') report "FAIL: MASK" severity failure;
    assert TWO_W = 2 * W report "FAIL: TWO_W p1" severity failure;
    wait;
  end process;
  p2 : process
    variable sum : integer := 0;
  begin
    for i in 1 to 3 loop
      sum := sum + TWO_W;
    end loop;
    assert sum = 6 * W and s = 2 * W report "FAIL: TWO_W p2" severity failure;
    assert arr_t'high = W - 1 report "FAIL: arr_t" severity failure;
    o <= sum;
    wait;
  end process;
end architecture;

entity m45_vhdl_constant_initializer_reports is
end entity;

architecture t of m45_vhdl_constant_initializer_reports is
  signal o8, o4 : integer;
begin
  u8 : entity work.m45_vhdl_constant_initializer_reports_c
    generic map (W => 8) port map (o => o8);
  u4 : entity work.m45_vhdl_constant_initializer_reports_c
    generic map (W => 4) port map (o => o4);
  process
  begin
    wait for 1 ns;
    assert o8 = 48 and o4 = 24 report "FAIL: outputs" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
