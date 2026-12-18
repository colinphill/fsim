-- fsim: top=bf_vhdl_alias_view_bounds_once(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2 c) 2), d), 14.4.2.1, 14.4.2.6: an object alias whose
-- subtype indication defines an index range views the object with that
-- range, whose bounds are evaluated once, when the alias declaration is
-- elaborated; so are an object's own index bounds (5.3.2.2). A later change
-- of a variable the bounds read changes neither the view nor the elements
-- its indexes select, nor its attributes. The attributes of such an alias
-- are its view's, also when its bounds are a formal's value. (Audit r43 P1:
-- the element of `a` was chosen with the variable's current value; the
-- 'LEFT of a bit_vector view of a formal was the formal's.) Vivado xsim
-- 2025.2.1 agrees; nvc 1.16 re-reads N for 'LEFT and 'RIGHT.
entity bf_vhdl_alias_view_bounds_once is
end entity;

architecture sim of bf_vhdl_alias_view_bounds_once is
  procedure views(constant v : in string) is
    variable n : integer := 1;
    alias a : string(n to n + v'length - 1) is v;
    alias d : string(n + v'length - 1 downto n) is v;
  begin
    n := 2;
    assert a(2) = 'b' report "a(2) " & a(2) severity failure;
    assert d(2) = 'd' report "d(2) " & d(2) severity failure;
    assert a'left = 1 and a'right = 5 and a'low = 1 and a'high = 5
      report "a'left " & integer'image(a'left) severity failure;
    assert d'left = 5 and d'right = 1 and d'low = 1 and d'high = 5
      report "d'left " & integer'image(d'left) severity failure;
    assert a'length = 5 and d'length = 5 and a'ascending and not d'ascending
      severity failure;
    n := 3;
    assert a(5) = 'e' and d(5) = 'a' severity failure;
  end procedure;

  procedure objects(constant k : in integer) is
    variable n : integer := k;
    variable s : string(n to n + 2) := "xyz";
    variable b : bit_vector(n to n + 2) := "011";
    alias as3 : string(1 to 3) is s;
    alias ab3 : bit_vector(1 to 3) is b;
  begin
    n := 7;
    assert s'left = 2 and s'right = 4 and b'left = 2 and b'right = 4 severity failure;
    assert as3(2) = 'y' and as3(3) = 'z' report "as3(2) " & as3(2) severity failure;
    assert ab3(2) = '1' and ab3(1) = '0' severity failure;
  end procedure;

  procedure formal_view(constant k : in integer; variable v : inout bit_vector) is
    alias a : bit_vector(k to k + 2) is v;
  begin
    assert a'left = 2 and a'right = 4 and a'length = 3 and a'low = 2 and a'high = 4
      report "a'left " & integer'image(a'left) & " a'right " & integer'image(a'right)
      severity failure;
    assert a(3) = '1' and a(2) = '0' severity failure;
    a(4) := '0';
  end procedure;
begin
  process
    variable s : bit_vector(1 to 3) := "011";
  begin
    views("abcde");
    objects(2);
    formal_view(2, s);
    assert s = "010" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
