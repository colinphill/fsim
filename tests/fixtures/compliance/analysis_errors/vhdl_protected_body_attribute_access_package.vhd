-- fsim-expect: FSIM-ELAB-VHATTR-014 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.6.3, 6.7: a protected type body may declare attributes,
-- and the type mark of an attribute declaration denotes neither an access
-- type nor a file type, in the body of a protected type of a package body
-- as anywhere.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8776).
package vhdl_protected_body_attribute_access_package is
  type pt is protected
    procedure run;
  end protected;
end package;

package body vhdl_protected_body_attribute_access_package is
  type pt is protected body
    type cell is record
      x : integer;
    end record;
    type link is access cell;
    attribute a : link;
    procedure run is
    begin
      null;
    end procedure;
  end protected body;
end package body;

entity vhdl_protected_body_attribute_access_package_tb is
end entity;

architecture test of vhdl_protected_body_attribute_access_package_tb is
begin
  process
    variable o : work.vhdl_protected_body_attribute_access_package.pt;
  begin
    o.run;
    wait;
  end process;
end architecture;
