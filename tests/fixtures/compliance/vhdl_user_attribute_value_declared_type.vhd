-- fsim: top=vhdl_user_attribute_value_declared_type(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.7, 7.2, 8.6: the value of a user-defined attribute name
-- has the type of the attribute declaration, as the declaration's type mark
-- denotes where it is written. Neither the type COLOR nor its literals are
-- visible where `vuavdt_pkg'r` is used (only `use work.vuavdt_pkg;`, 12.4);
-- the value is still of type COLOR and equals `vuavdt_pkg.green`. The
-- implicit "=" of COLOR is not directly visible either (12.4), so it is
-- named by selection (8.3). Expected values from the LRM; not verified on a
-- commercial simulator.
package vuavdt_pkg is
  type color is (red, green, blue);
  attribute r : color;
  attribute r of vuavdt_pkg : package is green;
end package;

use work.vuavdt_pkg;
entity vhdl_user_attribute_value_declared_type is
end entity;

architecture a of vhdl_user_attribute_value_declared_type is
begin
  check : process
  begin
    assert vuavdt_pkg."="(vuavdt_pkg'r, vuavdt_pkg.green)
      report "r /= green" severity failure;
    assert vuavdt_pkg.color'pos(vuavdt_pkg'r) = 1 report "pos /= 1" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
