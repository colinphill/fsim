-- fsim: top=m43_metavalue_composite_generic_actual(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.6.2, 14.4.2.1, 11.8: a composite generic actual (or
-- default) that calls a function is evaluated when the instance is
-- elaborated, and the generic has the value the call returns, whatever
-- STD_ULOGIC values its elements have ('H', 'X', 'U' are values of the
-- formal's subtype like '0' and '1'). Generate conditions read the elements
-- of that value. fsim used to reject such an actual with
-- FSIM-ELAB-GENERIC-004 ("not a locally static packed value") when an
-- element was neither '0' nor '1'. Values verified on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package m43_mcga_pkg is
  function pattern(sel : integer) return std_logic_vector;
end package;
package body m43_mcga_pkg is
  function pattern(sel : integer) return std_logic_vector is
    variable v : std_logic_vector(3 downto 0);
  begin
    if sel = 1 then
      v := "0HX0";
    elsif sel = 2 then
      v := "U1ZL";
    else
      v := "0110";
    end if;
    return v;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.m43_mcga_pkg.all;
entity m43_mcga_sub is
  generic (g : std_logic_vector(3 downto 0); d : std_logic_vector(3 downto 0) := pattern(2));
  port (hits : out natural := 0);
end entity;
architecture a of m43_mcga_sub is
  signal count : natural := 0;
begin
  g3 : if g(3) = '0' generate
    process begin hits <= 1; wait; end process;
  end generate;
  g2 : if g(2) = 'H' generate
    process begin wait for 1 ns; report "g(2) = 'H'"; wait; end process;
  end generate;
  g2n : if g(2) /= 'H' generate
    process begin report "FAIL: g(2) is not 'H'" severity failure; wait; end process;
  end generate;
  g1 : if g(1) = 'X' generate
    process begin wait for 2 ns; report "g(1) = 'X'"; wait; end process;
  end generate;
  g1n : if g(1) /= 'X' generate
    process begin report "FAIL: g(1) is not 'X'" severity failure; wait; end process;
  end generate;
  d3 : if d(3) = 'U' and d(1) = 'Z' generate
    process begin wait for 3 ns; report "d(3) = 'U' and d(1) = 'Z'"; wait; end process;
  end generate;
  d3n : if not (d(3) = 'U' and d(1) = 'Z') generate
    process begin report "FAIL: d is not U1ZL" severity failure; wait; end process;
  end generate;
  process
  begin
    wait for 4 ns;
    assert g = "0HX0" report "FAIL: g read at run time" severity failure;
    assert d = "U1ZL" report "FAIL: d read at run time" severity failure;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.m43_mcga_pkg.all;
entity m43_metavalue_composite_generic_actual is
end entity;
architecture sim of m43_metavalue_composite_generic_actual is
  signal hits : natural;
begin
  u : entity work.m43_mcga_sub generic map (g => pattern(1)) port map (hits => hits);
  process
  begin
    wait for 5 ns;
    assert hits = 1 report "FAIL: g(3) = '0' generate missing" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
