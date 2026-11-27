-- fsim: top=e5_package_instance_actual_values(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.9, 14.4.1: a generic-mapped package is elaborated with
-- its actuals, never with the defaults of the uninstantiated package. Here
-- the defaults (N => 0, M => 1) would divide by zero, give NATURAL the value
-- -1 and index outside BIT_VECTOR(0 downto 0); the actuals of the design-unit
-- instance and of the instance declared in a package make every declaration
-- and statement legal. Vivado xsim 2025.2.1 accepts it and prints:
--   k 2 r 3 bit '1'
--   inner k 5 r 4 bit '1'
--   PASS
package e5_package_instance_actual_values_g is
  generic (N : integer := 0; M : integer := 1);
  constant k : integer := 10 / N;
  constant r : natural := M - 2;
  function pick return bit;
end package;

package body e5_package_instance_actual_values_g is
  function pick return bit is
    variable a : bit_vector(M downto 0) := (others => '1');
  begin
    return a(3);
  end function;
end package body;

package e5_package_instance_actual_values_i is
  new work.e5_package_instance_actual_values_g generic map (N => 5, M => 5);

package e5_package_instance_actual_values_outer is
  package inner is new work.e5_package_instance_actual_values_g
    generic map (N => 2, M => 6);
end package;

entity e5_package_instance_actual_values is
end entity;

architecture test of e5_package_instance_actual_values is
begin
  process
    alias i is work.e5_package_instance_actual_values_i;
    alias o is work.e5_package_instance_actual_values_outer.inner;
  begin
    report "k " & integer'image(i.k) & " r " & integer'image(i.r)
      & " bit " & bit'image(i.pick);
    report "inner k " & integer'image(o.k) & " r " & integer'image(o.r)
      & " bit " & bit'image(o.pick);
    assert i.k = 2 and i.r = 3 and i.pick = '1'
      and o.k = 5 and o.r = 4 and o.pick = '1'
      report "wrong instance values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
