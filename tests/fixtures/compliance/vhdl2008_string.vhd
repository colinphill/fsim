-- fsim: top=bf_vhdl_string_extremum_result_bounds top=bf_vhdl_string_formal_element_write(sim) top=bf_vhdl_string_formal_range_local(sim) top=bf_vhdl_string_formal_slice_bounds(sim) top=bf_vhdl_string_function_result_range(sim) top=bf_vhdl_string_generic_bounds top=bf_vhdl_string_member_runtime_slice(t) top=bf_vhdl_string_slice_of_runtime_slice(sim) top=bf_vhdl_string_slice_of_slice_target(sim) top=bf_vhdl_string_slice_out_actual(sim) top=bf_vhdl_string_slice_target_others_aggregate(sim) top=m40_string_function_runtime_range(test) top=m45_string_character_array_conversion(a) top=vhdl_string_aggregate_targets_batch57(sim) top=vhdl_string_concat_context_controls_batch59(sim) top=vhdl_string_function_result_bounds_batch59(sim) top=vhdl_string_left_bound_elaborated(test) top=vhdl_string_ordering(sim) top=vhdl_string_ordering_formals(sim) top=vhdl_string_port_driven_nul_batch57(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_string_extremum_result_bounds ====
-- MAXIMUM and MINIMUM of two strings return one of them, with its own index range (IEEE 1076-2008 5.3.2.4,
-- 6.4.2.2): returned by a function, as the initial value of an architecture's constant, and as a generic's actual.
entity bf_vhdl_string_extremum_result_child is
  generic (text : string; left, right : integer);
end entity;

architecture test of bf_vhdl_string_extremum_result_child is
begin
  assert text'left = left and text'right = right
    report "generic " & integer'image(text'left) & " " & integer'image(text'right) severity failure;
end architecture;

entity bf_vhdl_string_extremum_result_bounds is
end entity;

architecture test of bf_vhdl_string_extremum_result_bounds is
  constant low : string(2 to 4) := "ell";
  constant high : string(7 downto 6) := "rl";
  constant greater : string := maximum(low, high);
  constant lesser : string := minimum(low, high);
  constant nested : string := minimum(maximum(low, high), high);

  function larger(a, b : string) return string is
  begin
    return maximum(a, b);
  end function;
  function clamp(a, b, c : string) return string is
  begin
    return minimum(maximum(a, b), c);
  end function;
  function through_constant(a, b : string) return string is
    constant chosen : string := maximum(a, b);
  begin
    return chosen;
  end function;
  function either(a, b : string) return string is
    variable other : string(1 to 2) := "zz";
  begin
    if a'length = 3 then
      return maximum(a, b);
    end if;
    return other;
  end function;

  constant from_call : string := larger(low, high);

  procedure check(name, value : string; left, right : integer; expected : string) is
  begin
    assert value'left = left and value'right = right and value = expected
      report name & " " & integer'image(value'left) & " " & integer'image(value'right) & " " & value
      severity failure;
  end procedure;
begin
  child : entity work.bf_vhdl_string_extremum_result_child
    generic map (text => maximum(low, high), left => 7, right => 6);

  process
    variable a : string(2 to 4) := "ell";
    variable b : string(7 downto 6) := "rl";
  begin
    check("greater", greater, 7, 6, "rl");
    check("lesser", lesser, 2, 4, "ell");
    check("nested", nested, 7, 6, "rl");
    check("from_call", from_call, 7, 6, "rl");
    check("larger of constants", larger(low, high), 7, 6, "rl");
    wait for 1 ns;
    check("larger", larger(a, b), 7, 6, "rl");
    check("larger swapped", larger(b, a), 7, 6, "rl");
    check("clamp", clamp(a, b, b), 7, 6, "rl");
    check("through_constant", through_constant(a, b), 7, 6, "rl");
    check("either", either(a, b), 7, 6, "rl");
    check("either other", either(b, a), 1, 2, "zz");
    a(2) := 'z';
    check("larger z", larger(a, b), 2, 4, "zll");
    check("clamp z", clamp(a, b, b), 7, 6, "rl");
    check("through_constant z", through_constant(a, b), 2, 4, "zll");
    assert larger(a, b)'left = 2 and larger(b, a)'right = 4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_formal_element_write ====
-- IEEE 1076-2008 4.2.2.2, 8.4: an unconstrained STRING formal has its
-- actual's index range; an element assignment to it (`v(v'left) := 'A'`)
-- names the element at that index, for ascending, descending and
-- slice actuals.
entity bf_vhdl_string_formal_element_write is
end entity;

architecture sim of bf_vhdl_string_formal_element_write is
  procedure mark(v : inout string) is
  begin
    v(v'left) := 'A';
    v(v'right) := 'Z';
  end procedure;
  procedure fill(v : out string) is
  begin
    v := (v'range => 'o');
    v(v'left) := 'A';
  end procedure;
begin
  process
    variable d8 : string(8 downto 1) := "dddddddd";
    variable s8 : string(1 to 8) := "ssssssss";
    variable u4 : string(3 to 6) := "uuuu";
    variable ok : boolean := true;
  begin
    mark(d8);
    ok := ok and d8 = "AddddddZ";
    mark(u4);
    ok := ok and u4 = "AuuZ";
    fill(s8(3 to 6));
    ok := ok and s8 = "ssAoooss";
    d8 := "dddddddd";
    fill(d8(6 downto 2));
    ok := ok and d8 = "ddAooood";
    if ok then
      report "PASS";
    else
      report "FAIL d8=" & d8 & " s8=" & s8 & " u4=" & u4;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_formal_range_local ====
-- IEEE 1076-2008 4.2.2.2, 5.3.2.2, 16.2.3: a local STRING declared with
-- the range (or the reverse range) of an unconstrained STRING formal has the
-- actual's direction: for a descending actual, `string(s'range)` descends
-- and `string(s'reverse_range)` ascends, with the actual's length, also
-- when initialized from an aggregate of others.
entity bf_vhdl_string_formal_range_local is
end entity;

architecture sim of bf_vhdl_string_formal_range_local is
  function f(s : string) return string is
    variable q : string(s'reverse_range);
  begin
    for i in s'range loop
      q(i) := s(i);
    end loop;
    return q;
  end function;

  function g(s : string) return string is
    variable q : string(s'range);
  begin
    assert q'left = s'left and q'right = s'right and q'length = s'length
      report "g range" severity failure;
    for i in s'range loop
      q(i) := s(i);
    end loop;
    q(q'left) := '<';
    q(q'right) := '>';
    return q;
  end function;

  -- Initialized from an aggregate whose length is the local's: the
  -- actual's, in either direction (9.3.3.3).
  function dots(s : string) return string is
    variable u : string(s'range) := (others => '.');
    variable r : string(s'reverse_range) := (others => '-');
  begin
    assert u'length = s'length and r'length = s'length
      and u'left = s'left and r'left = s'right report "dots range" severity failure;
    u(u'left) := 'L';
    r(r'right) := 'R';
    return u & r;
  end function;
begin
  process
    variable p : string(1 to 6) := "abcdef";
    variable d : string(9 downto 4) := "ghijkl";
  begin
    assert g(p) = "<bcde>" and g(d) = "<hijk>" and g(p(2 to 4)) = "<c>"
      and g(d(8 downto 6)) = "<i>" report "g" severity failure;
    assert f(p) = "fedcba" and f(d) = "lkjihg" and f(p(2 to 4)) = "dcb"
      and f(d(8 downto 6)) = "jih" and f("xyz") = "zyx" report "f" severity failure;
    assert dots(p) = "L.....-----R" and dots(d) = "L.....-----R"
      and dots(p(2 to 3)) = "L.-R" and dots(d(8 downto 8)) = "LR" report "dots" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_formal_slice_bounds ====
-- IEEE 1076-2008 8.5, 6.4.2.2, 4.2.2.2, 9.3.5, 9.3.6: a slice of an
-- unconstrained STRING formal has the bounds of its discrete range, a
-- written one or the one a range attribute denotes, and so do a STRING
-- constant it initializes and a formal it is passed to; a qualified
-- expression or a conversion to STRING has its operand's range. The
-- formal's actual is a variable (7 downto 5) or a function result
-- (9 downto 7) (audit r27 S1: these took 1 to N).
entity bf_vhdl_string_formal_slice_bounds is
end entity;

architecture sim of bf_vhdl_string_formal_slice_bounds is
  function b(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right);
  end function;

  function dn(n : integer) return string is
    variable r : string(9 downto 10 - n) := (others => 'd');
  begin
    return r;
  end function;

  procedure p(tag : string; s : string; ok : inout boolean) is
    constant k1 : string := s(s'range);
    constant k2 : string := string'(s);
    constant k3 : string := s(s'left downto s'right);
    constant k4 : string := s(s'high downto s'low);
    constant k5 : string := s(s'left downto s'right + 1);
    constant k6 : string := string'(s(s'range));
    constant k7 : string := string(s);
    constant whole : string := b(s);
    constant short : string := integer'image(s'left) & "," & integer'image(s'right + 1);
    procedure expect(name, got, want : string) is
    begin
      report tag & " " & name & " " & got;
      if got /= want then
        report tag & " " & name & ": got " & got & ", expected " & want severity error;
        ok := false;
      end if;
    end procedure;
  begin
    expect("k1", b(k1), whole);
    expect("k2", b(k2), whole);
    expect("k3", b(k3), whole);
    expect("k4", b(k4), whole);
    expect("k5", b(k5), short);
    expect("k6", b(k6), whole);
    expect("k7", b(k7), whole);
    expect("actual range", b(s(s'range)), whole);
    expect("actual written", b(s(s'left downto s'right)), whole);
  end procedure;
begin
  process
    variable v : string(7 downto 5) := "xyz";
    variable ok : boolean := true;
  begin
    p("variable", v, ok);
    p("function result", dn(3), ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_function_result_range ====
-- IEEE 1076-2008 4.2.2.2, 6.4.2.2, 16.2: a function returning the
-- unconstrained STRING returns its value with that value's index range, not
-- 1 to its length. Passed to an unconstrained formal, initializing an
-- unconstrained constant, or giving an object's range, it keeps it; a
-- concatenation's result is 1 to its length (9.2.5).
package bf_vhdl_string_function_result_range_pkg is
  function id(s : string) return string;
  function tail(s : string) return string;
  function b(s : string) return string;
end package;

package body bf_vhdl_string_function_result_range_pkg is
  function id(s : string) return string is
  begin
    return s;
  end function;

  function tail(s : string) return string is
  begin
    return s(s'left) & s;
  end function;

  function b(s : string) return string is
  begin
    return integer'image(s'left) & ":" & integer'image(s'right) & ":"
      & boolean'image(s'ascending);
  end function;
end package body;

use work.bf_vhdl_string_function_result_range_pkg.all;

entity bf_vhdl_string_function_result_range is
end entity;

architecture sim of bf_vhdl_string_function_result_range is
  -- An architecture constant initialized by a call: its value is used on a
  -- path that does not run before its bounds are read (audit r22 R22-1).
  constant ka : string := id("abc");
  signal go : boolean := false;
  -- A qualified expression or a conversion to STRING (the unconstrained
  -- type mark) has its operand's range (9.3.5, 9.3.6; audit r22 P2).
  function qualified(s : string) return string is
  begin
    return string'(s);
  end function;

  function converted(s : string) return string is
  begin
    return string(s);
  end function;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & " want " & want severity failure;
  end procedure;

  -- A subprogram nested in the one whose constant it reads sees the
  -- constant's range (audit r22b R22b-1).
  procedure outer(x : string; want_x : string) is
    constant k : string := id(x);
    variable v : string(k'range) := k;
    procedure inner is
    begin
      check(b(k), want_x);
      check(b(v), want_x);
      assert v(k'right) = x(x'right) report "inner last" severity failure;
    end procedure;
  begin
    check(b(k), want_x);
    inner;
  end procedure;

  procedure t(x : string; want_x, want_tail : string) is
    constant k1 : string := id(x);
    variable v1 : string(k1'range);
  begin
    check(b(id(x)), want_x);
    check(b(k1), want_x);
    check(b(v1), want_x);
    check(b(id(id(x))), want_x);
    check(b(qualified(x)), want_x);
    -- A slice or element of the result is of its range (8.4, 8.5; audit r22
    -- R22-P1).
    check(id(x)(x'range) & id(x)(x'left) & id(x)(x'right),
      x & x(x'left) & x(x'right));
    check(b(converted(x)), want_x);
    check(b(tail(x)), want_tail);
  end procedure;
begin
  process
    variable d : string(9 downto 6) := "wxyz";
    variable e : string(3 to 5) := "abc";
    variable n : integer := 3;
  begin
    for i in 1 to 3 loop
      t(d, "9:6:false", "1:5:true");
      t(e, "3:5:true", "1:4:true");
    end loop;
    check(b(id(d)), "9:6:false");
    -- An aggregate actual of one range choice known at run time has its
    -- bounds, in the index subtype's direction (9.3.3.3; audit r22 R22-P6;
    -- the descending choice is left out: nvc and xsim differ there).
    check(b((n to n + 2 => 'r')), "3:5:true");
    check(b(qualified(d)) & " " & b(converted(d)), "9:6:false 9:6:false");
    outer(d, "9:6:false");
    outer(e, "3:5:true");
    if go then
      report ka;
    end if;
    check(integer'image(ka'left) & ":" & integer'image(ka'right) & ":"
      & integer'image(ka'length), "1:3:3");
    check(b(id("xy")), "1:2:true");
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_generic_bounds ====
-- A generic of type STRING has the index range of its actual: the one a constant was declared with,
-- the one of the value a function returns, or 1 to N for a string literal (IEEE 1076-2008 6.5.6.2,
-- 5.3.2.2, 9.3.2).
package bf_vhdl_string_generic_bounds_pkg is
  function letters(first : natural) return string;
  function down(last : natural) return string;
end package;

package body bf_vhdl_string_generic_bounds_pkg is
  function letters(first : natural) return string is
    variable result : string(first to first + 2) := "xyz";
  begin
    return result;
  end function;

  function down(last : natural) return string is
    variable result : string(last + 2 downto last) := "pqr";
  begin
    return result;
  end function;
end package body;

entity bf_vhdl_string_generic_bounds_leaf is
  generic (given : string; first, last : natural; content : string);
end entity;

architecture test of bf_vhdl_string_generic_bounds_leaf is
begin
  process
    variable position : natural := 1;
  begin
    assert given'left = first and given'right = last
      report "bounds " & integer'image(given'left) & " " & integer'image(given'right) severity failure;
    assert given(first) = content(1) and given(last) = content(content'length)
      report "ends" severity failure;
    for i in given'range loop
      assert given(i) = content(position) report "element " & integer'image(i) severity failure;
      position := position + 1;
    end loop;
    assert position = content'length + 1 report "length" severity failure;
    assert given = content report "value " & given severity failure;
    wait;
  end process;
end architecture;

use work.bf_vhdl_string_generic_bounds_pkg.all;

entity bf_vhdl_string_generic_bounds is
end entity;

architecture test of bf_vhdl_string_generic_bounds is
  constant text     : string(7 to 9) := "abc";
  constant reversed : string(4 downto 1) := "wxyz";
  constant kept     : string := letters(5);
begin
  named    : entity work.bf_vhdl_string_generic_bounds_leaf generic map (text, 7, 9, "abc");
  backward : entity work.bf_vhdl_string_generic_bounds_leaf generic map (reversed, 4, 1, "wxyz");
  open_one : entity work.bf_vhdl_string_generic_bounds_leaf generic map (kept, 5, 7, "xyz");
  called   : entity work.bf_vhdl_string_generic_bounds_leaf generic map (letters(7), 7, 9, "xyz");
  falling  : entity work.bf_vhdl_string_generic_bounds_leaf generic map (down(3), 5, 3, "pqr");
  spelled  : entity work.bf_vhdl_string_generic_bounds_leaf generic map ("hello", 1, 5, "hello");
  joined   : entity work.bf_vhdl_string_generic_bounds_leaf
    generic map (letters(7) & "!", 1, 4, "xyz!");

  process
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_member_runtime_slice ====
-- IEEE 1076-2008 8.5, 10.6.2.1: a slice whose bounds are known only when
-- the statement runs, of a STRING element of a record element of an array
-- variable selected by a run-time index, as an assignment target: the
-- elements of the slice's range are replaced and the others are kept. A
-- null slice is assigned a null array. Found in gate BF P2 (UVVM
-- methods_pkg pattern `flags(k).flag_name(1 to k) := ...`): the
-- assignment was rejected at elaboration.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
entity bf_vhdl_string_member_runtime_slice is
end entity;

architecture t of bf_vhdl_string_member_runtime_slice is
  type t_flag is record
    flag_name : string(1 to 8);
    n         : integer;
  end record;
  type t_flags is array (natural range <>) of t_flag;
begin
  p : process is
    variable flags : t_flags(1 to 3) := (others => ((others => NUL), 0));
    variable s     : string(1 to 3) := "xyz";
    variable k     : integer := 2;
  begin
    flags(k).flag_name(1 to k) := s(1 to k);
    assert flags(2).flag_name = "xy" & (3 to 8 => NUL)
      report "FAIL prefix slice" severity failure;
    k := 3;
    flags(k - 2).flag_name(k + 1 to k + 3) := s;
    assert flags(1).flag_name = (1 to 3 => NUL) & "xyz" & (7 to 8 => NUL)
      report "FAIL middle slice" severity failure;
    flags(k).flag_name(k + 1 to k) := "";
    assert flags(3).flag_name = (1 to 8 => NUL)
      report "FAIL null slice" severity failure;
    assert flags(2).flag_name(1 to 2) = "xy" and flags(1).n = 0
      report "FAIL other elements" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_slice_of_runtime_slice ====
-- A slice of a slice is indexed by the inner slice's own index range
-- (IEEE 1076-2008 8.5): `va(k + 1 to 5)(3 to 4)` with k = 1 is "cd". With
-- the inner slice's bounds known only at run time the outer slice was
-- positioned as if the inner slice ran from 1 ("de").
entity bf_vhdl_string_slice_of_runtime_slice is
end entity;

architecture sim of bf_vhdl_string_slice_of_runtime_slice is
begin
  process
    variable errors : natural := 0;
    variable va : string(1 to 6) := "abcdef";
    variable vd : string(6 downto 1) := "abcdef";
    variable k : integer := 1;

    procedure check(what, got, want : string) is
    begin
      if got /= want then
        report what & ": got '" & got & "', expected '" & want & "'"
          severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    check("run-time inner left", va(k + 1 to 5)(3 to 4), "cd");
    check("run-time inner and outer", va(k + 1 to 5)(k + 2 to 4), "cd");
    check("run-time inner right", va(2 to k + 4)(2 to 3), "bc");
    check("descending", vd(5 downto k + 1)(4 downto 3), "cd");
    check("null outer", va(k + 1 to 5)(4 to 3), "");
    check("static inner", va(2 to 5)(3 to 4), "cd");
    k := 2;
    check("after k changes", va(k + 1 to 5)(4 to 5), "de");
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_slice_of_slice_target ====
-- A slice of a slice keeps its prefix's index values (IEEE 1076-2008 8.5):
-- as an assignment target it names those elements of the object, counted
-- from the object's left bound, not the inner slice's. `v(2 to 5)(2 to 3)
-- := "XY"` wrote from the first character, and on a LINE the whole value
-- was replaced.
library std;
use std.textio.all;

entity bf_vhdl_string_slice_of_slice_target is
end entity;

architecture sim of bf_vhdl_string_slice_of_slice_target is
begin
  process
    variable errors : natural := 0;
    variable v : string(1 to 5);
    variable w : string(5 downto 1);
    variable k : integer := 2;
    variable l : line;

    procedure check(what, got, want : string) is
    begin
      if got /= want then
        report what & ": got '" & got & "', expected '" & want & "'"
          severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure check(what : string; got, want : integer) is
    begin
      if got /= want then
        report what & ": got " & integer'image(got) & ", expected "
          & integer'image(want) severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    v := "abcde";
    v(2 to 5)(2 to 3) := "XY";
    check("inner left 2", v, "aXYde");
    v := "abcde";
    v(2 to 5)(4 to 5) := "XY";
    check("at the right end", v, "abcXY");
    v := "abcde";
    v(k to 5)(3 to 4) := "XY";
    check("run-time inner range", v, "abXYe");
    v := "abcde";
    v(1 to 4)(2 to 4)(3 to 3) := "Q";
    check("three levels", v, "abQde");
    w := "abcde";
    w(4 downto 1)(3 downto 2) := "XY";
    check("descending", w, "abXYe");
    l := new string'("abcde");
    l(1 to 5)(2 to 3) := "XY";
    check("LINE slice of slice", l.all, "aXYde");
    check("LINE left", l'left, 1);
    check("LINE right", l'right, 5);
    l.all(2 to 5)(4 to 5) := "PQ";
    check("LINE .all slice of slice", l.all, "aXYPQ");
    l(k to 4)(3 to 3) := "#";
    check("LINE run-time inner range", l.all, "aX#PQ");
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_slice_out_actual ====
-- IEEE 1076-2008 4.2.2.1, 8.5: a slice of a STRING variable as the actual
-- of an out or inout STRING formal: the formal is the slice's value and
-- range, and its value goes back to the slice only; the rest of the
-- variable and its length are unchanged.
entity bf_vhdl_string_slice_out_actual is
end entity;

architecture sim of bf_vhdl_string_slice_out_actual is
  procedure setp(v : inout string) is
  begin
    v(v'left to v'left + 3) := "abcd";
  end procedure;
  procedure fill(v : out string) is
  begin
    v := (v'range => 'o');
  end procedure;
  procedure nop(v : inout string) is
  begin
  end procedure;
  procedure bump(v : inout string; seen : out string) is
  begin
    seen := v;
    v := (v'range => 'z');
  end procedure;
begin
  process
    variable s8 : string(1 to 8) := "ssssssss";
    variable d8 : string(8 downto 1) := "dddddddd";
    variable t3 : string(1 to 3);
    variable ok : boolean := true;
  begin
    setp(s8(3 to 8));
    ok := ok and s8 = "ssabcdss" and s8'length = 8;
    fill(d8(6 downto 2));
    ok := ok and d8 = "ddoooood";
    s8 := "12345678";
    bump(s8(4 to 6), t3);
    ok := ok and t3 = "456" and s8 = "123zzz78";
    -- Null slices, also past the end, leave the variable as it is.
    nop(s8(5 to 2));
    nop(s8(20 to 10));
    ok := ok and s8 = "123zzz78";
    if ok then
      report "PASS";
    else
      report "FAIL s8=" & s8 & " d8=" & d8 & " t3=" & t3;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_slice_target_others_aggregate ====
-- An aggregate of one OTHERS choice assigned to a slice of a STRING has
-- the slice's index range (9.3.3.3, 10.6.2.1), also when only run time
-- gives the range: a range attribute of a formal, a LINE's object. One
-- range-attribute choice gives the aggregate that range.
library std;
use std.textio.all;

entity bf_vhdl_string_slice_target_others_aggregate is
end entity;

architecture sim of bf_vhdl_string_slice_target_others_aggregate is
  function mk(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
  function mkd(l, r : integer) return string is
    variable a : string(l downto r) := (others => '.');
  begin
    return a;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure check(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got " & got & " want " & want severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(x : string; xd : string) is
      variable v : string(1 to 5) := "abcde";
      variable w : string(5 downto 1) := "abcde";
      variable l : line := new string'("abcde");
      variable c : character := 'q';
    begin
      v(x'range) := (others => 'Z');
      check("variable", v, "aZZZe");
      v(x'range) := (others => c);
      check("variable element", v, "aqqqe");
      w(xd'range) := (others => 'Y');
      check("descending", w, "aYYYe");
      l.all(x'range) := (others => 'Z');
      check("line object", l.all, "aZZZe");
      l(x'range) := (others => 'W');
      check("line implicit", l.all, "aWWWe");
      l.all(2 to 3) := (others => 'X');
      check("line static", l.all, "aXXWe");
      v(x'right to x'left) := (others => 'N');
      check("null slice", v, "aqqqe");
      v(x'range) := (x'range => 'P');
      check("range choice", v, "aPPPe");
      l.all(x'range) := (xd'reverse_range => 'R');
      check("line reverse range choice", l.all, "aRRRe");
    end procedure;
  begin
    u(mk(2, 4), mkd(4, 2));
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== m40_string_function_runtime_range ====
-- IEEE 1076-2008 4.2.1, 5.3.2.2, 8.4, 16.2.3: a function whose return type
-- is the unconstrained STRING returns a value with the index range of the
-- value its return statement gives. Here that is a local variable whose
-- declared range has bounds known only when the declaration is elaborated
-- (n + 1 to n + 3, n + 3 downto n + 1): the result keeps that range, its
-- direction and its elements in order. Values verified on Vivado xsim
-- 2025.2.1.
entity m40_string_function_runtime_range is
end entity;

architecture test of m40_string_function_runtime_range is
    function up(n : integer) return string is
        variable r : string(n + 1 to n + 3) := "xyz";
    begin
        return r;
    end function;
    function down(n : integer) return string is
        variable r : string(n + 3 downto n + 1) := "xyz";
    begin
        return r;
    end function;
begin
    process
        variable n : integer := 4;
    begin
        assert up(n)'left = 5 report "up'left" severity failure;
        assert up(n)'right = 7 report "up'right" severity failure;
        assert up(n)(6) = 'y' report "up(6)" severity failure;
        assert up(n) = "xyz" report "up value" severity failure;
        assert down(n)'left = 7 report "down'left" severity failure;
        assert down(n)'low = 5 report "down'low" severity failure;
        assert not down(n)'ascending report "down'ascending" severity failure;
        assert down(n)(7) = 'x' report "down(7)" severity failure;
        assert down(n) = "xyz" report "down value" severity failure;
        report "A " & integer'image(up(n)'left) & " " & up(n)(6) & " "
            & integer'image(down(n)'left) & down(n);
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== m45_string_character_array_conversion ====
-- IEEE 1076-2008 9.3.6: STRING and another one-dimensional array of
-- CHARACTER are closely related. A conversion to STRING has the operand's
-- characters and bounds; one to a constrained STRING subtype has the
-- subtype's bounds and the operand's characters. F-K-V180: fsim rejected
-- STRING(c) of an array of CHARACTER in every context (an assignment, a
-- return, a report, an operand of "="). Vivado xsim 2025.2.1 agrees except
-- for the bounds of str4(c): it gives the operand's (3, 6), where 9.3.6 b)
-- says "the bounds of the result are those imposed by the target subtype"
-- (1, 4); fsim follows the LRM.
entity m45_string_character_array_conversion is
end entity;
architecture a of m45_string_character_array_conversion is
  type chars is array (positive range <>) of character;
  subtype str4 is string(1 to 4);
  function bounds(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right);
  end function;
  function to_text return string is
    variable c : chars(1 to 4) := (others => 'a');
  begin
    c(4) := 'z';
    return string(c);
  end function;
begin
  p : process
    variable s : string(1 to 4);
    variable c : chars(3 to 6) := "bbby";
    variable ok : boolean := true;
    procedure check(what, got, expected : string) is
    begin
      if got /= expected then
        report what & ": " & got & " /= " & expected severity error;
        ok := false;
      end if;
    end procedure;
  begin
    s := string(c);
    check("assignment", s, "bbby");
    s := str4(c);
    check("constrained subtype", s, "bbby");
    check("operand", "<" & string(c) & ">", "<bbby>");
    check("bounds", bounds(string(c)), "3,6");
    check("constrained bounds", bounds(str4(c)), "1,4");
    check("return", to_text, "aaaz");
    if string(c) /= "bbby" then
      report "relation" severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_string_aggregate_targets_batch57 ====
-- Constrained STRING values and function results split into CHARACTER targets.
entity vhdl_string_aggregate_targets_batch57 is
end entity;

architecture sim of vhdl_string_aggregate_targets_batch57 is
  subtype character_pair_t is string(1 to 2);

  function returned_pair return character_pair_t is
  begin
    return "cd";
  end function;

  signal first_signal : character;
  signal second_signal : character;
begin
  process
    variable source_text : character_pair_t := ('A', NUL);
    variable first_value : character;
    variable second_value : character;
  begin
    (first_value, second_value) := source_text;
    assert first_value = 'A' and second_value = NUL
      report "FAIL variable STRING aggregate target" severity failure;

    (first_value, second_value) := returned_pair;
    assert first_value = 'c' and second_value = 'd'
      report "FAIL function STRING aggregate target" severity failure;

    (first_signal, second_signal) <= source_text after 1 ns;
    wait for 1 ns;
    assert first_signal = 'A' and second_signal = NUL
      report "FAIL projected STRING signal aggregate target"
      severity failure;

    (first_signal, second_signal) <= returned_pair after 1 ns;
    wait for 1 ns;
    assert first_signal = 'c' and second_signal = 'd'
      report "FAIL projected function STRING signal aggregate target"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_string_concat_context_controls_batch59 ====
entity vhdl_string_concat_context_controls_batch59 is
end entity;

architecture sim of vhdl_string_concat_context_controls_batch59 is
  signal source_text : string(5 downto 3) := "aba";

  function count_as(
    value : string;
    expected_left : integer;
    expected_right : integer;
    expected_ascending : boolean;
    expected_count : integer) return integer is
    variable count : integer := 0;
  begin
    assert value'left = expected_left
      report "STRING concatenation context control left bound was incorrect"
      severity failure;
    assert value'right = expected_right
      report "STRING concatenation context control right bound was incorrect"
      severity failure;
    assert value'ascending = expected_ascending
      report "STRING concatenation context control direction was incorrect"
      severity failure;
    for index in value'range loop
      if value(index) = 'a' then
        count := count + 1;
      end if;
    end loop;
    assert count = expected_count
      report "STRING concatenation context control contents were incorrect"
      severity failure;
    return count;
  end function;

  impure function make_piece(selector : integer) return string is
  begin
    assert selector = 0 severity failure;
    return source_text;
  end function;

  function append_a(value : string) return integer is
  begin
    return count_as(value & 'a', 1, 4, true, 3);
  end function;
begin
  context_controls : process
  begin
    -- The function result has runtime data and an unconstrained STRING
    -- profile, so the concatenation has no statically known operand length.
    assert count_as(make_piece(0) & "x", 1, 4, true, 2) = 2
      report "call-valued STRING concatenation context failed"
      severity failure;

    -- The formal is unconstrained and the expression's value is read through
    -- a signal. This exercises dynamic formal context and bounds propagation.
    assert append_a(source_text) = 3
      report "dynamic unconstrained STRING formal concatenation failed"
      severity failure;

    -- Context must reach aggregates through both concatenation levels.
    assert count_as((('b', 'a') & source_text) & ('a', 'b'),
        1, 7, true, 4) = 4
      report "nested positional CHARACTER aggregate context failed"
      severity failure;

    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_string_function_result_bounds_batch59 ====
-- Function results preserve explicit bounds through aliases and call chains.
entity vhdl_string_function_result_bounds_batch59 is
end entity;

architecture sim of vhdl_string_function_result_bounds_batch59 is
  type marked_text is array (positive range <>) of character;
  constant other_text : marked_text(1 to 15) := "hello, world! x";
  signal current_character : character := 'x';

  function change_bounds(value : string; left_bound, right_bound : positive)
      return string is
    alias rebased : string(left_bound to right_bound) is value;
  begin
    return rebased;
  end function;

  function change_to_null(value : string) return string is
    alias empty : string(101 to 100) is value;
  begin
    return empty;
  end function;

  impure function make_text(value : character) return string is
    variable text : string(1 to 15);
  begin
    text := "hello, world! " & value;
    return change_bounds(text, 101, 115);
  end function;

  function make_empty return string is
    variable empty : string(1 to 0);
  begin
    return change_to_null(empty);
  end function;

  function get_left(value : string) return integer is
  begin
    return value'left;
  end function;

  function get_right(value : string) return integer is
  begin
    return value'right;
  end function;

  function get_ascending(value : string) return boolean is
  begin
    return value'ascending;
  end function;

  function get_length(value : string) return integer is
  begin
    return value'length;
  end function;

  function family_of(value : string) return integer is
  begin
    return 1;
  end function;

  function family_of(value : marked_text) return integer is
  begin
    return 2;
  end function;
begin
  check : process
    variable text : string(1 to 15);
    variable empty : string(1 to 0);
  begin
    text := make_text(current_character);
    assert text = "hello, world! x"
        and get_left(make_text(current_character)) = 101
        and get_right(make_text(current_character)) = 115
        and get_ascending(make_text(current_character))
        and get_length(make_text(current_character)) = 15
      report "STRING function result lost explicit alias bounds"
      severity failure;

    empty := make_empty;
    assert empty'length = 0
        and get_left(make_empty) = 101
        and get_right(make_empty) = 100
        and get_ascending(make_empty)
        and get_length(make_empty) = 0
      report "null STRING function result lost its explicit bounds"
      severity failure;

    assert family_of(other_text) = 2
      report "a distinct CHARACTER-array type selected the STRING overload"
      severity failure;

    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_string_left_bound_elaborated ====
-- IEEE 1076-2008 14.4.2.1, 5.3.2.2: the index constraint `n to n + 3` of a
-- STRING variable is evaluated when its declaration is elaborated; a later
-- assignment to n does not change the variable's index range. Values
-- verified on Vivado xsim 2025.2.1.
entity vhdl_string_left_bound_elaborated is
end entity;

architecture test of vhdl_string_left_bound_elaborated is
  procedure p(k : integer) is
    variable n : integer := k;
    variable s : string(n to n + 3) := "abcd";
    variable count : integer := 0;
  begin
    n := 100;
    assert s'left = 2 and s'right = 5 and s(k + 1) = 'b'
      report "s bounds " & integer'image(s'left) & " " & integer'image(s'right)
      severity failure;
    for i in s'range loop
      assert s(i) = character'val(character'pos('a') + i - 2)
        report "s(" & integer'image(i) & ")" severity failure;
      count := count + 1;
    end loop;
    assert count = 4 severity failure;
  end procedure;
begin
  process
    variable n : integer := 5;
    variable s : string(n to n + 3) := "wxyz";
  begin
    n := 0;
    assert s'left = 5 and s(6) = 'x'
      report "process s'left " & integer'image(s'left) severity failure;
    s(8) := 'q';
    assert s = "wxyq" report "s = " & s severity failure;
    p(2);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_string_ordering ====
-- IEEE 1076-2008 9.2.3: the predefined ordering of a one-dimensional array of
-- a discrete type (STRING, and a user array of CHARACTER) is lexicographic
-- from the left element, elements ordered by position, a proper prefix less
-- than the longer array; operands of equal and of different lengths.
-- Expected values from the LRM; not verified on another simulator.
entity vhdl_string_ordering is
end entity;

architecture sim of vhdl_string_ordering is
  type text is array (positive range <>) of character;
begin
  process
    variable a : string(1 to 2) := "ab";
    variable b : string(1 to 2) := "ac";
    variable c : string(1 to 1) := "a";
    variable d : string(5 downto 3) := "ab~";
    variable e : string(1 to 0);
    variable hi : string(1 to 1) := (1 => character'val(200));
    variable t1 : text(1 to 3) := "xyz";
    variable t2 : text(1 to 2) := "xz";
  begin
    assert a < b severity failure;
    assert not (b < a) severity failure;
    assert a <= b and b >= a and b > a severity failure;
    assert a <= a and a >= a and not (a > a) and not (a < a) severity failure;
    assert not (string'("ab") < string'("a")) severity failure;
    assert string'("a") < string'("ab") severity failure;
    assert c < a and a > c severity failure;
    assert a < d and d > a severity failure;
    assert e < c and e <= e and not (e < e) severity failure;
    assert a < hi severity failure;
    assert "abc" > a severity failure;
    assert t1 < t2 and not (t2 <= t1) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_string_ordering_formals ====
-- IEEE 1076-2008 9.2.3: the predefined ordering of STRING is lexicographic
-- from the left element, CHARACTER elements ordered by position, a proper
-- prefix less than the longer string; here on unconstrained STRING formals
-- whose actuals are slices of run-time length (4.2.2.2: the formals take the
-- actuals' bounds). 9.2.5: A & B of such formals is their concatenation.
-- Expected values from the LRM; not verified on another simulator.
entity vhdl_string_ordering_formals is
end entity;

architecture sim of vhdl_string_ordering_formals is
  function less(a : string; b : string) return boolean is
  begin
    return a < b;
  end function;
  function less_equal(a : string; b : string) return boolean is
  begin
    return a <= b;
  end function;
  function greater(a : string; b : string) return boolean is
  begin
    return a > b;
  end function;
  function at_least(a : string; b : string) return boolean is
  begin
    return a >= b;
  end function;
  function cat(a : string; b : string) return string is
  begin
    return a & b;
  end function;
begin
  process
    variable n : integer := 3;
    variable v : string(1 to 6) := "abcdef";
  begin
    -- "abc" < "bcd"
    assert less(v(1 to n), v(2 to n + 1)) severity failure;
    assert not less(v(2 to n + 1), v(1 to n)) severity failure;
    -- "ab" < "abc": a proper prefix is less
    assert less(v(1 to n - 1), v(1 to n)) severity failure;
    assert not less(v(1 to n), v(1 to n - 1)) severity failure;
    -- equal values
    assert not less(v(1 to n), v(1 to n)) severity failure;
    assert less_equal(v(1 to n), v(1 to n)) severity failure;
    assert at_least(v(1 to n), v(1 to n)) severity failure;
    -- "c" > "abcdef"
    assert greater(v(n to n), v(1 to 6)) severity failure;
    assert not greater(v(1 to n), v(1 to n)) severity failure;
    -- a null string is less than any other string
    assert less(v(n + 1 to n), v(1 to 1)) severity failure;
    assert less_equal(v(n + 1 to n), v(n + 1 to n)) severity failure;
    -- against a literal and a static object
    assert less(v(1 to n), "abd") severity failure;
    assert at_least("abcdef", v(1 to n)) severity failure;
    assert cat(v(1 to n), v(n to 5)) = "abccde" severity failure;
    assert cat(v(1 to n), v(n to 5))'length = 6 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_string_port_driven_nul_batch57 ====
-- A child STRING port must read the live mapped signal value, including NUL,
-- after the parent drives it; unconstrained formals retain the actual bounds.
entity vhdl_string_port_driven_child_batch57 is
  port (value : in string);
end entity;

architecture verify of vhdl_string_port_driven_child_batch57 is
  procedure check_text(
    actual : in string;
    expected_first : in character;
    expected_last : in character;
    result : out boolean) is
  begin
    result := actual'left = 3
      and actual'right = 2
      and actual'length = 2
      and actual(actual'left) = expected_first
      and actual(actual'right) = expected_last;
  end procedure;

  procedure check_empty(actual : in string; result : out boolean) is
  begin
    result := actual'left = 3
      and actual'right = 4
      and actual'length = 0;
  end procedure;
begin
  check : process
    variable result : boolean;
  begin
    if value'length = 0 then
      check_empty(value, result);
      assert result
        report "FAIL null STRING bounds changed through procedure formal"
        severity failure;
      assert value'left = 3 and value'right = 4
        report "FAIL child null STRING port lost its exact bounds"
        severity failure;
      assert value'ascending = false and value'length = 0
        report "FAIL child null STRING port lost direction or length"
        severity failure;
    else
      wait for 2 ns;
      check_text(value, character'val(0), 'A', result);
      assert result
        report "FAIL unconstrained STRING formal lost the driven NUL value or bounds"
        severity failure;
      assert value'left = 3 and value'right = 2
        report "FAIL child STRING port lost descending bounds"
        severity failure;
      assert value'ascending = false and value'length = 2
        report "FAIL child STRING port lost direction or length"
        severity failure;
      assert value(3) = character'val(0) and value(2) = 'A'
        report "FAIL child STRING port did not read driven NUL bytes"
        severity failure;
    end if;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;

entity vhdl_string_port_driven_nul_batch57 is
end entity;

architecture sim of vhdl_string_port_driven_nul_batch57 is
  signal driven : string(3 downto 2) := "xy";
  signal empty_driven : string(3 downto 4);
  component vhdl_string_port_driven_child_batch57 is
    port (value : in string);
  end component;
begin
  reader : vhdl_string_port_driven_child_batch57 port map (
    value => driven);
  empty_reader : vhdl_string_port_driven_child_batch57 port map (
    value => empty_driven);

  drive : process
  begin
    wait for 1 ns;
    driven(3) <= character'val(0);
    driven(2) <= 'A';
    wait;
  end process;
end architecture;
