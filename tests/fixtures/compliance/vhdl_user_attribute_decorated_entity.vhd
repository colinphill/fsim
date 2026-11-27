-- fsim: top=vhdl_user_attribute_decorated_entity(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 7.2, 8.6: an attribute specification decorates the named
-- entities its entity name list denotes in its own declarative part, and
-- an attribute name `x'r` has the value of the specification decorating
-- the named entity its prefix denotes there (12.3: the innermost visible
-- declaration of `s`). A block-local signal `s` hides the architecture's
-- `s`; each has its own value of `r`. An alias denotes the aliased entity
-- (6.6, 8.6), so `outer_s'r` is the architecture signal's value. Two
-- overloaded functions `f` are decorated with different values through
-- signatures (7.2 entity designator, 4.5.3), and the signature after the
-- prefix (8.6) selects one. Expected values from the LRM; not verified on
-- a commercial simulator.
entity vhdl_user_attribute_decorated_entity is
end entity;

architecture a of vhdl_user_attribute_decorated_entity is
  attribute r : integer;
  signal s : bit;
  attribute r of s : signal is 1;
  alias outer_s : bit is s;
  function f (x : integer) return integer is
  begin
    return x;
  end function;
  function f (x : bit) return integer is
  begin
    return 0;
  end function;
  attribute r of f [integer return integer] : function is 10;
  attribute r of f [bit return integer] : function is 20;
begin
  outer : process
  begin
    assert s'r = 1 report "outer s'r /= 1" severity failure;
    assert f [integer return integer]'r = 10
      report "f [integer return integer]'r /= 10" severity failure;
    assert f [bit return integer]'r = 20
      report "f [bit return integer]'r /= 20" severity failure;
    wait;
  end process;

  inner : block
    signal s : bit;
    attribute r of s : signal is 2;
  begin
    check : process
    begin
      assert s'r = 2 report "block s'r /= 2" severity failure;
      assert outer_s'r = 1 report "outer_s'r /= 1" severity failure;
      report "PASS";
      wait;
    end process;
  end block;
end architecture;
