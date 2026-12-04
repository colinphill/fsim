-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 12.2, 12.4 a): within a design unit the unit's simple name is
-- a homograph whose immediate scope encloses the place (an architecture
-- body's scope is the body; a primary unit's encloses its secondary units),
-- so a potentially visible declaration of the same designator is not made
-- directly visible. nvc 1.23.1 and Vivado xsim 2025.2.1 reject this unit.
-- Expected: FSIM-VHDL-TYPE-001 (k names the package, not the constant).
-- fsim-standard: 2008
package t67_p is
  attribute foo : boolean;
  constant bar : integer := 5;
  constant k : integer := 1;
end package;
use work.t67_p.all;
package k is
  constant c : integer := k;
end package;
