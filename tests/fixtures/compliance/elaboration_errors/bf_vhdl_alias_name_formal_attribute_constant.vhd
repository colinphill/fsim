-- fsim-expect: FSIM-ELAB-VHALIAS-005 top=bf_vhdl_alias_name_formal_attribute_constant stage=compile std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2 c), 8.1: the name an object alias aliases is a static
-- name. A constant declared in a subprogram is elaborated with each call
-- (14.6), so it is no globally static primary (9.4.3), and it is locally
-- static only when its initial value is (9.4.2 b)): V'HIGH of an
-- unconstrained formal is not, its subtype being the actual's (9.4.2 l),
-- 4.2.2.2). (Audit r44 F5: accepted.) nvc 1.16 "aliased name is not
-- static"; Vivado xsim 2025.2.1 VRFC 10-8737 "alias object must be a static
-- name".
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_alias_name_formal_attribute_constant is
end entity;

architecture test of bf_vhdl_alias_name_formal_attribute_constant is
  function high_element(v : std_logic_vector) return std_logic is
    constant hi : integer := v'high;
    alias x : std_logic is v(hi);
  begin
    return x;
  end function;
  signal s : std_logic_vector(7 downto 0) := x"A5";
begin
  process
  begin
    wait for 1 ns;
    report std_logic'image(high_element(s));
    wait;
  end process;
end architecture;
