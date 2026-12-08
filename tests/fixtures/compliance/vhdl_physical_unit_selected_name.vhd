-- fsim: top=vhdl_physical_unit_selected_name std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.2.4.1, 8.3: the unit name of a physical literal is a name,
-- so an expanded name selects a unit of a package (WORK.P.CM) and of
-- STD.STANDARD (STD.STANDARD.NS) without a use clause. Vivado xsim 2025.2.1
-- prints PASS; nvc 1.23.1 refuses the expanded unit names.
package vhdl_physical_unit_selected_name_pkg is
  type dist is range 0 to 1000000
    units
      mm;
      cm = 10 mm;
    end units;
end package;

entity vhdl_physical_unit_selected_name is
end entity;

architecture sim of vhdl_physical_unit_selected_name is
  constant d : work.vhdl_physical_unit_selected_name_pkg.dist
    := 5 work.vhdl_physical_unit_selected_name_pkg.cm;
  constant t : time := 3 std.standard.ns;
begin
  process
  begin
    wait for 2 std.standard.ns;
    -- No use clause makes the package's "=" for DIST visible: compare
    -- position numbers (16.2.3: 'POS of a physical value is in its base unit).
    if work.vhdl_physical_unit_selected_name_pkg.dist'pos(d) = 50 and t = 3 ns
      and now = 2 ns then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;
