-- fsim-expect: FSIM-ELAB-VHATTR-014 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.7: the type mark of an attribute declaration denotes
-- neither an access type nor a file type, in a package body as anywhere.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8776).
package e5_package_body_attribute_access is
  procedure run;
end package;

package body e5_package_body_attribute_access is
  type cell is record
    x : integer;
  end record;
  type link is access cell;
  attribute a : link;
  procedure run is
  begin
    null;
  end procedure;
end package body;

entity e5_package_body_attribute_access_tb is
end entity;

architecture a of e5_package_body_attribute_access_tb is
begin
  process
  begin
    work.e5_package_body_attribute_access.run;
    wait;
  end process;
end architecture;
