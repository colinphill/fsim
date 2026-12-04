-- fsim: top=be_r5_vhdl_fixed_to_float(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.10, float_generic_pkg to_float (UFIXED / SFIXED) with
-- size_res and with sizes: the fixed value rounded once to the float format
-- (gate BE R5, next-gate-found entry 167). Vivado xsim 2025.2.1 prints PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;
use ieee.float_pkg.all;
entity be_r5_vhdl_fixed_to_float is end entity;
architecture a of be_r5_vhdl_fixed_to_float is
begin
  process
    variable uf : ufixed(3 downto -3) := to_ufixed(2.5, 3, -3);
    variable sf : sfixed(3 downto -3) := to_sfixed(-1.25, 3, -3);
    variable sz : sfixed(3 downto -3) := to_sfixed(0.0, 3, -3);
    variable f : float32;
  begin
    f := to_float(uf, f);
    assert to_real(f) = 2.5 report "ufixed size_res" severity failure;
    f := to_float(sf, f);
    assert to_real(f) = -1.25 report "sfixed size_res" severity failure;
    f := to_float(sf, 8, 23);
    assert to_real(f) = -1.25 report "sfixed sizes" severity failure;
    f := to_float(sz, f);
    assert to_real(f) = 0.0 report "zero" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
