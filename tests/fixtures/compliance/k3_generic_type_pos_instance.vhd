-- fsim: top=k3_generic_type_pos_instance(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.3, 5.8.4, 16.2.2, 4.9: a formal generic type of the
-- discrete class `type t is (<>)` is a type mark, so T'HIGH and T'POS(X)
-- are predefined attributes of it. A generic-mapped package denotes the
-- actual: T'POS(T'HIGH) is 1 for BIT ('0', '1') and 3 for SEVERITY_LEVEL
-- (NOTE, WARNING, ERROR, FAILURE), 16.3.
package k3_generic_type_pos_pkg is
  generic (type t is (<>));
  constant last : integer := t'pos(t'high);
  constant first : integer := t'pos(t'low);
end package;

entity k3_generic_type_pos_instance is
end entity;

architecture a of k3_generic_type_pos_instance is
  package bits is new work.k3_generic_type_pos_pkg generic map (t => bit);
  package levels is new work.k3_generic_type_pos_pkg
    generic map (t => severity_level);
begin
  process
  begin
    assert bits.last = 1
      report "bit'pos(bit'high) " & integer'image(bits.last) severity failure;
    assert bits.first = 0
      report "bit'pos(bit'low) " & integer'image(bits.first) severity failure;
    assert levels.last = 3
      report "severity_level'pos(severity_level'high) "
        & integer'image(levels.last) severity failure;
    assert levels.first = 0
      report "severity_level'pos(severity_level'low) "
        & integer'image(levels.first) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
