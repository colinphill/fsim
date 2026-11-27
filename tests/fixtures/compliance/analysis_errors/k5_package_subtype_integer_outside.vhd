-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.2.1: 0 to 4 is not compatible with BASE_T (0 to 3);
-- decided when the package is analyzed.
package k5_package_integer_types is
  subtype base_t is integer range 0 to 3;
  subtype bad_t is base_t range 0 to 4;
end package;
