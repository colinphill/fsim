-- fsim-expect: FSIM-ELAB-VHATTR-014 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.7: the type mark of an attribute declaration denotes
-- neither an access type nor a file type; the uninstantiated package is
-- checked when it is analyzed (4.7, 4.9).
-- Vivado xsim 2025.2.1 rejects the uninstantiated package too (xvhdl VRFC 10-8776).
package e5_generic_package_attribute_access is
  generic (n : integer := 1);
  procedure run;
end package;

package body e5_generic_package_attribute_access is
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
