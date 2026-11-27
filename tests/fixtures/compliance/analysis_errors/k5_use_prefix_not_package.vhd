-- fsim-expect: FSIM-VHDL-NAME-005 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.4: a use clause's selected name identifies
-- declarations contained within the package or library its prefix
-- denotes. The prefix WORK.P.C denotes a constant, neither a library nor a
-- package.
package k5_use_prefix_not_package_p is
  constant c : integer := 1;
end package;

use work.k5_use_prefix_not_package_p.c.all;

entity k5_use_prefix_not_package is
end entity;

architecture a of k5_use_prefix_not_package is
begin
end architecture;
