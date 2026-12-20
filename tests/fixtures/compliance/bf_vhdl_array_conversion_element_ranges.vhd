-- fsim: top=bf_vhdl_array_conversion_element_ranges std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.6: array types are closely related when their element types are; the element subtypes may
-- differ in range, and each element of the result belongs to the target's.
entity bf_vhdl_array_conversion_element_ranges is
end entity;

architecture sim of bf_vhdl_array_conversion_element_ranges is
  type colour is (red, orange, yellow, green, blue);
  subtype warm is colour range red to yellow;
  type plain is array (0 to 3) of integer;
  type naturals is array (3 downto 0) of natural;
  type small is array (1 to 4) of integer range 0 to 100;
  type colours is array (0 to 2) of colour;
  type warms is array (0 to 2) of warm;
  type reals is array (0 to 1) of real;
  type positive_reals is array (0 to 1) of real range 0.0 to 10.0;
  type many is array (0 to 99) of integer;
  type many_small is array (0 to 99) of natural range 0 to 99;
  type grid is array (0 to 1, 0 to 2) of integer;
  type small_grid is array (0 to 1, 0 to 2) of natural;
  signal s : plain := (1, 2, 3, 4);
  signal n : naturals;
  function sum(v : naturals) return integer is
    variable total : integer := 0;
  begin
    for i in v'range loop
      total := total * 10 + v(i);
    end loop;
    return total;
  end function;
begin
  n <= naturals(s);
  process
    variable p : plain := (5, 6, 7, 8);
    variable a : small;
    variable c : colours := (red, yellow, orange);
    variable h : warms;
    variable r : reals := (1.5, 2.5);
    variable q : positive_reals;
    variable b : many;
    variable d : many_small;
    variable g : grid := ((1, 2, 3), (4, 5, 6));
    variable f : small_grid;
  begin
    wait for 1 ns;
    assert n(3) = 1 and n(0) = 4 report "signal" severity failure;
    for round in 1 to 200 loop
      a := small(p);
      assert a(1) = p(0) and a(4) = 8 report "small" severity failure;
      p := plain(a);
      assert sum(naturals(p)) = p(0) * 1000 + 678 report "argument" severity failure;
      h := warms(c);
      assert h(0) = red and h(1) = yellow and h(2) = orange report "colours" severity failure;
      q := positive_reals(r);
      assert q(0) = 1.5 and q(1) = 2.5 report "reals" severity failure;
      for i in b'range loop
        b(i) := (i * 7 + round) mod 100;
      end loop;
      d := many_small(b);
      assert d(0) = round mod 100 and d(99) = (693 + round) mod 100 report "many" severity failure;
      f := small_grid(g);
      assert f(0, 0) = 1 and f(1, 2) = 6 report "grid" severity failure;
      p(0) := round mod 10;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
