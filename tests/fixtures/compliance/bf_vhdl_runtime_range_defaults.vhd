-- fsim: top=bf_vhdl_runtime_range_defaults std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The implicit initial value of an object, and of each of its scalar subelements, is the left bound
-- of its subtype (IEEE 1076-2008 6.4.2.3) also when that bound is known only when the subtype's
-- declaration is elaborated (14.4.2.1): an enumeration range, the object an allocator creates
-- (9.3.7) and the elements of an array of run-time length.
entity bf_vhdl_runtime_range_defaults is
end entity;

architecture test of bf_vhdl_runtime_range_defaults is
  type color is (red, green, blue, black);

  procedure enumerations(low, high : color; ch : character) is
    subtype up is color range low to high;
    subtype down is color range high downto low;
    subtype text_range is character range ch to 'z';
    type pair is record
      a : up;
      b : color range high downto low;
      c : integer range 3 to 9;
      d : text_range;
    end record;
    type row is array (1 to 3) of down;
    type rows is array (1 to 2) of pair;
    variable u : up;
    variable d : down;
    variable t : text_range;
    variable p : pair;
    variable r : row;
    variable n : rows;
    procedure none(variable result : out up) is
    begin
    end procedure;
  begin
    assert u = low and d = high and t = ch report "scalar variables" severity failure;
    assert p.a = low and p.b = high and p.c = 3 and p.d = ch report "record elements" severity failure;
    assert r(1) = high and r(3) = high report "array elements" severity failure;
    assert n(1).a = low and n(2).b = high and n(2).d = ch report "nested elements" severity failure;
    u := high;
    none(u);
    assert u = low report "out formal" severity failure;
    d := low;
    assert d = low report "assignment" severity failure;
  end procedure;

  procedure allocated(n : integer; c : color) is
    subtype loc is integer range n to 1000;
    type pair is record
      x : loc;
      y : integer range n * 2 to 2000;
      z : color range c to black;
    end record;
    type row is array (1 to 3) of loc;
    type pair_access is access pair;
    type row_access is access row;
    variable p : pair_access := new pair;
    variable r : row_access := new row;
  begin
    assert p.x = n and p.y = 2 * n and p.z = c report "allocated record" severity failure;
    assert r(1) = n and r(3) = n report "allocated array" severity failure;
    deallocate(p);
    deallocate(r);
  end procedure;

  procedure lengths(n : integer; c : color) is
    subtype loc is integer range n to 1000;
    subtype hue is color range c to black;
    type open_row is array (natural range <>) of loc;
    type counted is array (1 to n) of loc;
    type falling is array (n downto 1) of integer range n * 3 to 1000;
    type hues is array (1 to n) of hue;
    variable o : open_row(1 to n);
    variable k : counted;
    variable f : falling;
    variable h : hues;
  begin
    for i in 1 to n loop
      assert o(i) = n and k(i) = n and f(i) = 3 * n and h(i) = c
        report "element " & integer'image(i) severity failure;
    end loop;
  end procedure;
begin
  process
  begin
    enumerations(green, black, 'q');
    enumerations(red, blue, 'a');
    allocated(3, blue);
    allocated(-7, green);
    lengths(3, blue);
    lengths(2, green);
    report "PASS";
    wait;
  end process;
end architecture;
