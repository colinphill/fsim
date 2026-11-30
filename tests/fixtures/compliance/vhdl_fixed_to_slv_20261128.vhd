-- fsim: top=vhdl_fixed_to_slv(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.10, fixed_generic_pkg TO_SLV / TO_SULV and the alias
-- TO_STDLOGICVECTOR: the result is a STD_LOGIC_VECTOR (ARG'LENGTH-1
-- downto 0) holding ARG's elements unchanged, left element first,
-- metavalues included, for UFIXED and SFIXED variables and signals.
-- Values from the package body, confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity vhdl_fixed_to_slv is
end entity;

architecture sim of vhdl_fixed_to_slv is
  signal us : ufixed(3 downto -2) := "011100";
  signal ss : sfixed(1 downto -3) := "10110";
begin
  process
    variable u : ufixed(3 downto -2) := "01X1H0";
    variable s : sfixed(3 downto -2) := "110010";
    variable sl : std_logic_vector(5 downto 0);
    variable sl5 : std_logic_vector(4 downto 0);
    variable su : std_ulogic_vector(5 downto 0);
    variable failures : natural := 0;
    procedure check(condition : boolean; what : string) is
    begin
      if not condition then
        report "FAIL " & what severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    sl := to_slv(u);
    check(sl = "01X1H0", "to_slv ufixed variable");
    sl := to_slv(s);
    check(sl = "110010", "to_slv sfixed variable");
    sl := to_slv(us);
    check(sl = "011100", "to_slv ufixed signal");
    sl5 := to_slv(ss);
    check(sl5 = "10110", "to_slv sfixed signal");
    su := to_sulv(u);
    check(su = "01X1H0", "to_sulv ufixed");
    sl := to_stdlogicvector(s);
    check(sl = "110010", "to_stdlogicvector sfixed");
    check(to_slv(u)(4) = '1' and to_slv(u)(3) = 'X', "to_slv element");
    if failures = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
