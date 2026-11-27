-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.2.1, 4.8: a subtype declared in a package body is
-- checked when the body is analyzed.
package k5_package_body_types is
  subtype base_t is integer range 0 to 3;
end package;
package body k5_package_body_types is
  subtype bad_t is base_t range -1 to 3;
end package body;
