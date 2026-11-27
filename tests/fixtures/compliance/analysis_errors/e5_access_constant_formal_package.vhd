-- fsim-expect: FSIM-ELAB-VHACCESS-030 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.2: an explicit interface constant of a subprogram
-- declared in a package shall not be of an access type. Vivado xsim
-- 2025.2.1 rejects it at analysis (xvhdl VRFC 10-3337: formal constant 'y'
-- cannot be of a file type or access type).
package e5_access_constant_formal_package is
  type uap is access bit_vector;
  procedure p(constant y : in uap);
end package;
