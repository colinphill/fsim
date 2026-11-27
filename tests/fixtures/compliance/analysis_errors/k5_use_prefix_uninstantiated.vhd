-- fsim-expect: FSIM-VHDL-NAME-005 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.4: it is an error if the prefix of a selected name in
-- a use clause denotes an uninstantiated package (4.7: a package with a
-- generic clause).
package k5_use_prefix_uninstantiated_g is
  generic (n : integer);
  constant k : integer := n;
end package;

use work.k5_use_prefix_uninstantiated_g.all;

entity k5_use_prefix_uninstantiated is
end entity;

architecture a of k5_use_prefix_uninstantiated is
begin
end architecture;
