-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 3.1, 4.3.1.1 (2019 5.2.1, 6.4.2.2): the locally static
-- range constraint 0 to 7 of a package constant is not compatible with
-- POSITIVE (1 to INTEGER'HIGH): 0 does not belong to it.
package vhdl_object_range_package_constant is
  constant k : positive range 0 to 7 := 1;
end package;
