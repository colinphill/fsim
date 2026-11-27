-- fsim: top=vhdl_user_attribute_entity_classes(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 7.2, 8.6: user-defined attribute values of named entities
-- of each entity class (entity, architecture, package, label, signal,
-- variable, constant, type, subtype, function, procedure, component,
-- literal, units, group, file), through `others` and `all`, and for
-- specifications written in a package and read through visibility (12.4).
-- Expected values from the LRM; not verified on a commercial simulator.
package vuaec_pkg is
  attribute tag : integer;
  attribute mark : boolean;
  type t is (red, green, blue);
  attribute tag of red : literal is 11;
  attribute tag of green [return t] : literal is 12;
  type dist is range 0 to 1000
    units
      mm;
      cm = 10 mm;
    end units;
  attribute tag of cm : units is 13;
  subtype st is integer range 0 to 9;
  attribute tag of t : type is 14;
  attribute tag of st : subtype is 15;
  constant c : integer := 3;
  constant c2 : integer := 4;
  attribute tag of c : constant is 16;
  attribute tag of others : constant is 18;
  function fn return integer;
  attribute tag of fn : function is 27;
  procedure p (x : integer);
  attribute tag of p : procedure is 17;
  attribute tag of vuaec_pkg : package is 19;
end package;

package body vuaec_pkg is
  function fn return integer is
  begin
    return 0;
  end function;
  procedure p (x : integer) is
  begin
  end procedure;
end package body;

use work.vuaec_pkg;
use work.vuaec_pkg.all;
entity vhdl_user_attribute_entity_classes is
  attribute tag of vhdl_user_attribute_entity_classes : entity is 22;
end entity;

architecture a of vhdl_user_attribute_entity_classes is
  signal s1, s2 : bit;
  attribute mark of all : signal is true;
  group pair is (signal, signal);
  group g : pair (s1, s2);
  attribute tag of g : group is 20;
  type ft is file of integer;
  file fh : ft;
  attribute tag of fh : file is 21;
  attribute tag of a : architecture is 23;
  component comp
  end component;
  attribute tag of comp : component is 24;
  attribute tag of check : label is 25;
begin
  check : process
    variable v : integer;
    attribute tag of v : variable is 26;
  begin
    assert red'tag = 11 report "red'tag /= 11" severity failure;
    assert green'tag = 12 report "green'tag /= 12" severity failure;
    assert cm'tag = 13 report "cm'tag /= 13" severity failure;
    assert t'tag = 14 report "t'tag /= 14" severity failure;
    assert st'tag = 15 report "st'tag /= 15" severity failure;
    assert c'tag = 16 report "c'tag /= 16" severity failure;
    assert c2'tag = 18 report "c2'tag /= 18" severity failure;
    assert fn'tag = 27 report "fn'tag /= 27" severity failure;
    assert p'tag = 17 report "p'tag /= 17" severity failure;
    assert vuaec_pkg'tag = 19 report "vuaec_pkg'tag /= 19" severity failure;
    assert g'tag = 20 report "g'tag /= 20" severity failure;
    assert fh'tag = 21 report "fh'tag /= 21" severity failure;
    assert vhdl_user_attribute_entity_classes'tag = 22
      report "entity'tag /= 22" severity failure;
    assert a'tag = 23 report "a'tag /= 23" severity failure;
    assert comp'tag = 24 report "comp'tag /= 24" severity failure;
    assert check'tag = 25 report "check'tag /= 25" severity failure;
    assert v'tag = 26 report "v'tag /= 26" severity failure;
    assert s1'mark and s2'mark report "s1'mark, s2'mark /= true" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
