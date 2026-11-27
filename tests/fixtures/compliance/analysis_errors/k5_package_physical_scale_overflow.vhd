-- fsim-expect: FSIM-ELAB-VHPHYSICAL-004 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.2.4.1: an implementation limit. The position number of
-- the secondary unit OVERFLOW (its value in primary units) exceeds the
-- range of position numbers fsim supports for a physical type; the
-- package is rejected when it is analyzed.
package k5_package_physical_types is
  type distance is range 0 to 2147483647 units
    tick;
    huge = 2147483647 tick;
    giant = 2147483647 huge;
    overflow = 4 giant;
  end units distance;
end package;
