-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.2, 5.4.1: only a variable can be of an access type;
-- the rule needs no generic value, so the uninstantiated package is checked
-- when it is analyzed (4.7, 4.9).
-- Vivado xsim 2025.2.1 rejects the uninstantiated package too (xvhdl VRFC 10-2366).
package e5_generic_package_access_constant is
  generic (n : integer := 1);
  procedure run;
end package;

package body e5_generic_package_access_constant is
  type cell is record
    x : integer;
  end record;
  type link is access cell;
  constant c : link := null;
  procedure run is
  begin
    null;
  end procedure;
end package body;
