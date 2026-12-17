-- fsim: top=bf_vhdl_string_function_result_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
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
