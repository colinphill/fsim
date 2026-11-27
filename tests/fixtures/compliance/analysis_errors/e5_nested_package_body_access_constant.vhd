-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.2, 5.4.1: only a variable can be of an access type; a
-- constant of a package body nested in a package body is checked at analysis.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-2366).
package e5_nested_package_body_access_constant is
  procedure run_outer;
end package;

package body e5_nested_package_body_access_constant is
  package inner is
    procedure run;
  end package inner;

  package body inner is
    type cell is record
      x : integer;
    end record;
    type link is access cell;
    constant c : link := null;
    procedure run is
    begin
      null;
    end procedure;
  end package body inner;

  procedure run_outer is
  begin
    inner.run;
  end procedure;
end package body;

entity e5_nested_package_body_access_constant_tb is
end entity;

architecture a of e5_nested_package_body_access_constant_tb is
begin
  process
  begin
    work.e5_nested_package_body_access_constant.run_outer;
    wait;
  end process;
end architecture;
