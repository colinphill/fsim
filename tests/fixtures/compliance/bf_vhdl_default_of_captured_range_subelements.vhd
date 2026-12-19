-- fsim: top=bf_vhdl_default_of_captured_range_subelements(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An object without an initial value starts at its subtype's leftmost value
-- (IEEE 1076-2008 6.4.2.3), each scalar subelement at its own subtype's:
-- a REAL subtype whose bounds are a generic, a conversion or an expression
-- of them (9.3.6, 6.5.6.2), and records and arrays whose element subtype's
-- range is known only when the enclosing function's declarations are
-- elaborated (14.4.2).
entity bf_vhdl_default_of_captured_range_subelements is
  generic (lo : integer := 3; hi : integer := 8; rg : real := 2.5);
end entity;

architecture sim of bf_vhdl_default_of_captured_range_subelements is
  subtype half is real range real(lo) + 0.5 to real(hi);
  subtype down is real range real(hi) downto real(lo);
  subtype gen is real range rg to 9.0;

  procedure leave(n : integer; r : out half; d : out down) is
  begin
    if n = 1 then r := real(hi); d := real(lo); end if;
  end procedure;

  function composite(a, b : integer) return integer is
    subtype loc is integer range a to b;
    subtype rloc is real range real(b) downto real(a);
    type pair is record
      tag : boolean;
      x : loc;
      y : integer range b downto a;
      r : rloc;
    end record;
    type locs is array (0 to 4) of loc;
    type pairs is array (1 to 3) of pair;
    type reals is array (0 to 2) of rloc;
    variable v : locs;
    variable p : pair;
    variable ps : pairs;
    variable rs : reals;
    variable sum : integer := 0;
  begin
    for i in v'range loop sum := sum + v(i); end loop;
    assert p.tag = false and p.x = a and p.y = b and p.r = real(b)
      report "record default" severity failure;
    for i in ps'range loop
      assert ps(i).x = a and ps(i).y = b and ps(i).r = real(b)
        report "array of records default" severity failure;
    end loop;
    for i in rs'range loop
      assert rs(i) = real(b) report "real array default" severity failure;
    end loop;
    return sum;
  end function;
begin
  process
    variable h : half;
    variable d : down;
    variable g : gen;
    variable r : integer;
  begin
    assert h = 3.5 and d = 8.0 and g = 2.5
      report "REAL locals " & real'image(h) & " " & real'image(d) & " " & real'image(g)
      severity failure;
    h := 7.0; d := 4.0;
    leave(0, h, d);
    assert h = 3.5 and d = 8.0
      report "REAL out formals " & real'image(h) & " " & real'image(d) severity failure;
    r := composite(3, 8);
    assert r = 15 report "composite(3, 8) = " & integer'image(r) severity failure;
    r := composite(-7, -2);
    assert r = -35 report "composite(-7, -2) = " & integer'image(r) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
