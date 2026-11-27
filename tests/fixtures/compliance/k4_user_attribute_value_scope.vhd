-- fsim: top=k4_user_attribute_value_scope(a) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 5.1, 1076-2019 7.2, 12.3: the value of a user-defined
-- attribute of a package is its specification's expression, whose names
-- (the unit pf of a physical type, an enumeration literal) are those
-- visible where the specification is written. A use of the attribute name
-- in another unit, placed earlier in the file than that unit's use clause
-- would be in force, still denotes them. The prefix of the attribute name
-- is resolved by visibility (8.6, 12.3, 12.4): `use work.k4_uavs_pkg;`
-- makes the package's simple name visible, `use work.k4_uavs_pkg.all;` its
-- declarations. Verified on Vivado xsim.
package k4_uavs_pkg is
  type resistance is range 0 to 1E9
    units
      pf;
      nf = 1000 pf;
    end units;
  type level is (low, mid, high);
  subtype st_res is resistance;
  attribute r : st_res;
  attribute l : level;
  attribute r of k4_uavs_pkg : package is 10000 pf;
  attribute l of k4_uavs_pkg : package is high;
end package;

use work.k4_uavs_pkg;
use work.k4_uavs_pkg.all;
entity k4_user_attribute_value_scope is
end entity;

architecture a of k4_user_attribute_value_scope is
begin
  check : process
  begin
    assert k4_uavs_pkg'r = 10 nf report "r /= 10 nf" severity failure;
    assert work.k4_uavs_pkg'r = 10000 pf report "work. r /= 10000 pf" severity failure;
    assert k4_uavs_pkg'l = high report "l /= high" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
