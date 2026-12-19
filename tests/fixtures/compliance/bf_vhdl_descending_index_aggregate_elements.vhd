-- fsim: top=bf_vhdl_descending_index_aggregate_elements(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3: a choice of a named array aggregate names the
-- element at that index, also when the array type's index subtype is
-- descending, and whatever the context constrains.
entity bf_vhdl_descending_index_aggregate_elements is
end entity;

architecture sim of bf_vhdl_descending_index_aggregate_elements is
  subtype down8 is integer range 7 downto 0;
  type dvec is array (down8 range <>) of character;
  subtype dv4 is dvec(3 downto 0);
  subtype uv4 is dvec(0 to 3);
  type col is (red, orange, yellow, green, blue);
  subtype dcol is col range blue downto red;
  type cvec is array (dcol range <>) of integer;
  subtype cv3 is cvec(green downto orange);
  type cfix is array (dcol range green downto orange) of integer;
  type full is array (dcol) of integer;
  type grid is array (down8 range <>, dcol range <>) of integer;
  subtype g22 is grid(1 downto 0, orange downto red);
  type rec is record v : dv4; n : integer; end record;

  constant kd : dv4 := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
  constant ku : uv4 := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
  constant kf : dvec := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
  constant ks : dvec := (5 => 'f', 3 => 'd', 4 => 'e');
  constant kr : dvec := (2 to 3 => 'x', 1 => 'y', 0 => 'z');
  constant kc : cv3 := (orange => 1, yellow => 2, green => 3);
  constant ko : cvec := (orange => 1, yellow => 2, green => 3);
  constant kx : cfix := (orange => 1, yellow => 2, green => 3);
  constant kl : full := (red => 0, orange => 1, yellow => 2, green => 3, blue => 4);
  constant krec : rec := (v => (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd'), n => 1);
  signal s : dv4 := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');

  -- Each element with its index: the range's direction is not in it.
  function t(x : dvec) return string is
    variable r : string(1 to 2 * x'length);
    variable k : positive := 1;
  begin
    for i in 0 to 7 loop
      if (x'ascending and i >= x'left and i <= x'right)
        or (not x'ascending and i <= x'left and i >= x'right) then
        r(k) := character'val(character'pos('0') + i);
        r(k + 1) := x(i);
        k := k + 2;
      end if;
    end loop;
    return r;
  end function;

  function f return dvec is
  begin
    return (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
  end function;

  procedure check(what, got, want : string) is
  begin
    assert got = want report what & ": " & got & ", not " & want severity failure;
  end procedure;
begin
  process
    constant all4 : string := "0a1b2c3d";
    variable d : dv4;
    variable u : uv4;
    variable c : cv3;
    variable g : g22;
    variable r : rec;
  begin
    check("constant", t(kd), all4);
    check("ascending constant", t(ku), all4);
    check("unconstrained constant", t(kf), all4);
    check("its left", integer'image(kf'left) & integer'image(kf'right), "30");
    check("mixed order", t(ks), "3d4e5f");
    check("range choice", t(kr), "0z1y2x3x");
    check("signal", t(s), all4);
    check("record constant", t(krec.v), all4);
    d := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
    check("variable", t(d), all4);
    d := (3 => 'd', 1 => 'b', 2 => 'c', 0 => 'a');
    check("variable, mixed order", t(d), all4);
    d := (0 => 'a', others => 'o');
    check("others", t(d), "0a1o2o3o");
    d := dvec'(0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
    check("qualified", t(d), all4);
    d := f;
    check("function result", t(d), all4);
    u := (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd');
    check("formal", t((0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd')), all4);
    check("formal 'left of a function", integer'image(f'length), "4");
    r := (v => (0 => 'a', 1 => 'b', 2 => 'c', 3 => 'd'), n => 2);
    check("record variable", t(r.v), all4);
    d := (others => '-');
    d(2 downto 1) := (1 => 'p', 2 => 'q');
    check("slice target", t(d), "0-1p2q3-");
    c := (orange => 1, yellow => 2, green => 3);
    assert c(orange) = 1 and c(yellow) = 2 and c(green) = 3 report "enumeration variable" severity failure;
    assert kc(orange) = 1 and kc(green) = 3 report "enumeration constant" severity failure;
    assert ko(orange) = 1 and ko(green) = 3 and ko'left = green report "open enumeration constant" severity failure;
    assert kx(orange) = 1 and kx(green) = 3 report "constrained array type" severity failure;
    assert kl(red) = 0 and kl(orange) = 1 and kl(blue) = 4 report "whole index subtype" severity failure;
    g := (0 => (red => 1, orange => 2), 1 => (red => 11, orange => 12));
    assert g(0, red) = 1 and g(0, orange) = 2 and g(1, red) = 11 and g(1, orange) = 12
      report "two dimensions" severity failure;
    s <= (0 => 'p', 1 => 'q', 2 => 'r', 3 => 's');
    wait for 1 ns;
    check("signal assignment", t(s), "0p1q2r3s");
    report "PASS";
    wait;
  end process;
end architecture;
