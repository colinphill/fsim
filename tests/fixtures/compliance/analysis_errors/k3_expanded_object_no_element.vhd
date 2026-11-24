-- fsim-expect: FSIM-ELAB-VHNAME-003 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.3: in WORK.P.S.E the prefix WORK.P.S denotes the signal S
-- of package P, an object of a record type, so the suffix E is the simple
-- name of an element of that record type. REC has no element E.
package k3_expanded_object_pkg is
  type rec is record
    a : integer;
  end record;
  signal s : rec;
end package;

entity k3_expanded_object_no_element is
end entity;

architecture a of k3_expanded_object_no_element is
begin
  process
    variable v : integer;
  begin
    v := work.k3_expanded_object_pkg.s.a;
    v := work.k3_expanded_object_pkg.s.e;
    wait;
  end process;
end architecture;
