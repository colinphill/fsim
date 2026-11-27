-- fsim: top=vhdl_alias_object_subtype_attribute(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2: an object alias declared without a subtype
-- indication has the subtype of the object its name denotes; 16.2.2: A'SUBTYPE
-- of such an alias is that subtype (here also through an alias of an alias
-- and an alias of a record element). Expected values from the LRM; not
-- verified on another simulator.
entity vhdl_alias_object_subtype_attribute is
end entity;

architecture sim of vhdl_alias_object_subtype_attribute is
  type pair is record
    small : integer range 2 to 5;
    word  : bit_vector(7 downto 4);
  end record;
begin
  process
    variable v : integer range 0 to 9 := 3;
    alias sa is v;
    alias sb is sa;
    variable w : sa'subtype := 7;
    variable x : sb'subtype := 8;
    variable p : pair := (small => 4, word => "1010");
    alias ps is p.small;
    alias pw is p.word;
    variable y : ps'subtype := 5;
    variable z : pw'subtype := "0110";
    subtype sa_t is sa'subtype;
    subtype sb_t is sb'subtype;
    subtype ps_t is ps'subtype;
  begin
    assert w = 7 severity failure;
    assert x = 8 severity failure;
    assert sa_t'low = 0 and sa_t'high = 9 severity failure;
    assert sb_t'high = 9 severity failure;
    assert y = 5 and ps_t'low = 2 and ps_t'high = 5 severity failure;
    assert z = "0110" and z'left = 7 and z'right = 4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
