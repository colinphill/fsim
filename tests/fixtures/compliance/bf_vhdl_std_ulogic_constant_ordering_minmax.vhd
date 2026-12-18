-- fsim: top=bf_vhdl_std_ulogic_constant_ordering_minmax(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- STD_ULOGIC values order by position (U X 0 1 Z W L H -, 9.2.3): constant
-- STD_LOGIC_VECTOR operands, arrays of a user type of STD_ULOGIC elements,
-- and the predefined MAXIMUM and MINIMUM of STD_ULOGIC (5.2.6).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_std_ulogic_constant_ordering_minmax is
end entity;
architecture sim of bf_vhdl_std_ulogic_constant_ordering_minmax is
  type ul_array is array (natural range <>) of std_ulogic;
  constant av : std_logic_vector(3 downto 0) := "X01Z";
  constant aw : std_logic_vector(3 downto 0) := "X01W";
  constant ua : ul_array(0 to 2) := "Z1H";
  constant ub : ul_array(0 to 2) := "W1-";
  constant folded : boolean := av < aw;
begin
  process
    variable x, y : std_ulogic;
    variable failures : natural := 0;
    procedure check(ok : boolean; tag : string) is
    begin
      if not ok then
        report tag severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    wait for 1 ns;
    check(folded, "folded constant ordering");
    check(av < aw, "constant <");
    check(av < "X01W", "constant < literal");
    check(not (av >= aw), "constant >=");
    check(aw > av, "constant >");
    check(ua < ub, "user array <");
    x := 'U'; y := '1';
    check(maximum(x, y) = '1', "maximum U 1");
    check(minimum(x, y) = 'U', "minimum U 1");
    x := '-'; y := 'H';
    check(maximum(x, y) = '-', "maximum - H");
    check(minimum(x, y) = 'H', "minimum - H");
    x := 'Z'; y := 'W';
    check(maximum(x, y) = 'W', "maximum Z W");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
