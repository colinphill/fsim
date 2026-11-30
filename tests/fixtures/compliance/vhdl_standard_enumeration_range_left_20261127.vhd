-- fsim: top=vhdl_standard_enumeration_range_left_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.3, 5.2.2.1, 16.3: the implicit default value of a
-- signal of a scalar subtype T is T'LEFT, so a subtype of BIT or BOOLEAN
-- with a range constraint starts at the left bound of that range, also as
-- a record or array element (these used to start at '0' and FALSE, the
-- type's own leftmost values). Vivado xsim 2025.2.1 passes every check.
entity vhdl_standard_enumeration_range_left_20261127 is
end entity;

architecture sim of vhdl_standard_enumeration_range_left_20261127 is
  subtype one is bit range '1' to '1';
  subtype yes is boolean range true to true;
  type rec is record
    f : one;
    g : yes;
  end record;
  type one_array is array (0 to 1) of one;
  signal b : one;
  signal o : boolean range true to true;
  signal y : yes;
  signal r : rec;
  signal a : one_array;
  signal c : character range 'a' to 'z';
begin
  process
  begin
    assert b = '1' report "FAIL: b" severity failure;
    assert o report "FAIL: o" severity failure;
    assert y report "FAIL: y" severity failure;
    assert r.f = '1' and r.g report "FAIL: record elements" severity failure;
    assert a(0) = '1' and a(1) = '1' report "FAIL: array elements" severity failure;
    assert c = 'a' report "FAIL: c" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
