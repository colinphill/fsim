-- fsim: top=vhdl_mode_view_basic_extended_elements_20261128(sim) top=m45_numeric_to_integer_metavalue_each_call(test) top=numeric_std_integer_division_warnings(test) top=d_object_subtype_attributes(a) top=bf_vhdl_2019_out_formal_range_names_earlier_formal(sim) top=bf_vhdl_2019_out_formal_range_names_formal_attribute(sim) top=physical_64_2019(sim) top=d8_protected_body_region(test) top=k3_protected_variable_alias(test) top=vhdl_protected_body_local_package_20261128(sim) top=m43_psl_report_clause(a) top=d8_range_record_subtype(a) top=bf_vhdl_record_of_mirrors top=vhdl_record_conversion_2019_20261126(sim) top=vhdl_record_element_collision_mode_view_20261128(sim) top=bf_vhdl_2019_recursive_formal_range_names_formal(sim) top=d8_reflection_index_conversion(test) top=k3_reflection_method_operators(a) top=k3_reflection_methods(a) top=d8_return_identifier_length(tb) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_mode_view_basic_extended_elements_20261128 ====
-- IEEE 1076-2019 6.5.2, 15.4.3: a mode view element names the record
-- element whose identifier it writes; f and \F\ are two elements, so the
-- view below gives f mode out and \F\ mode in (its converse the reverse).
-- The leaf drives f from \F\; the top drives \F\ and reads f back. Vivado
-- xsim 2025.2.1 passes every check.
package vhdl_mode_view_basic_extended_elements_pkg is
  type bus_t is record
    f : integer;
    \F\ : integer;
  end record;
  view leaf_v of bus_t is
    f : out;
    \F\ : in;
  end view;
end package;

use work.vhdl_mode_view_basic_extended_elements_pkg.all;
entity vhdl_mode_view_basic_extended_elements_leaf is
  port (p : view leaf_v);
end entity;
architecture rtl of vhdl_mode_view_basic_extended_elements_leaf is
begin
  p.f <= p.\F\ + 100;
end architecture;

use work.vhdl_mode_view_basic_extended_elements_pkg.all;
entity vhdl_mode_view_basic_extended_elements_20261128 is
end entity;
architecture sim of vhdl_mode_view_basic_extended_elements_20261128 is
  signal s : bus_t;
begin
  u : entity work.vhdl_mode_view_basic_extended_elements_leaf port map (p => s);
  s.\F\ <= 5;
  process
  begin
    wait for 1 ns;
    assert s.\F\ = 5 report "FAIL: s.\F\" severity failure;
    assert s.f = 105 report "FAIL: s.f" severity failure;
    report "s.f=" & integer'image(s.f) & " s.F=" & integer'image(s.\F\);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m45_numeric_to_integer_metavalue_each_call ====
--
-- NUMERIC_STD TO_INTEGER of a value holding a metavalue asserts "NUMERIC_STD.
-- TO_INTEGER: metavalue detected, returning 0" (severity WARNING) and returns
-- 0 on every call (IEEE 1076-2019 16.8.5.3, the NUMERIC_STD body): the same
-- call site run three times warns three times. Both a value of static length
-- (a signal) and one whose length is known only when the call runs (an
-- unconstrained formal of a function) warn. Counted by
-- STD.ENV.GetVhdlAssertCount (16.5.6). Vivado xsim 2025.2.1 issues none of
-- these package-body warnings (its own numeric_std); the results (0) agree.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m45_numeric_to_integer_metavalue_each_call is
end entity;

architecture test of m45_numeric_to_integer_metavalue_each_call is
  signal u : unsigned(3 downto 0) := "10X1";
  signal s : signed(3 downto 0) := "1X01";

  function conv(v : unsigned) return integer is
  begin
    return to_integer(v);
  end function;
begin
  process
    variable before, i : natural;
    variable failures : natural := 0;
    variable result : integer;
    variable w : unsigned(5 downto 0) := "00U000";
  begin
    before := std.env.GetVhdlAssertCount(warning);
    for k in 1 to 3 loop
      result := to_integer(u);
      if result /= 0 then failures := failures + 1; end if;
    end loop;
    if std.env.GetVhdlAssertCount(warning) - before /= 3 then
      failures := failures + 1;
    end if;
    before := std.env.GetVhdlAssertCount(warning);
    result := to_integer(s);
    if result /= 0 then failures := failures + 1; end if;
    for k in 1 to 2 loop
      result := conv(w);
      if result /= 0 then failures := failures + 1; end if;
    end loop;
    if std.env.GetVhdlAssertCount(warning) - before /= 3 then
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & natural'image(failures);
    end if;
    wait;
  end process;
end architecture;


-- ==== numeric_std_integer_division_warnings ====
--
-- NUMERIC_STD "/", "rem" and "mod" of a vector and an INTEGER or NATURAL
-- convert the integer to MAXIMUM(its NUM_BITS, the vector's length)
-- elements, so they never issue TO_SIGNED's or TO_UNSIGNED's "vector
-- truncated" warning; "/" (L: NATURAL; R: UNSIGNED), "/" (L: INTEGER;
-- R: SIGNED) and "mod" (L: SIGNED; R: INTEGER) warn "Quotient Truncated" or
-- "Modulus Truncated" when their result does not fit the vector's length
-- (IEEE 1076-2019 16.8.5.3, the NUMERIC_STD bodies A.24, A.26 and A.37).
-- The warnings are counted by STD.ENV.GetVhdlAssertCount (16.5.6). The
-- warning counts are not verified on a commercial simulator (Vivado xsim
-- 2025.2.1 issues none of these package-body warnings); the results checked
-- agree with xsim. The operations without a result check only count
-- warnings: xsim stops on "rem" and "mod" with an integer longer than the
-- vector (array sizes do not match) and gives "/" (L: SIGNED; R: INTEGER)
-- a nonzero result where A.25 returns zeros.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity numeric_std_integer_division_warnings is
end entity;

architecture test of numeric_std_integer_division_warnings is
begin
  process
    variable s, q : signed(3 downto 0);
    variable u, uq : unsigned(3 downto 0);
    variable before : natural;
    variable ok : boolean := true;
    procedure expect(added : natural; what : string) is
      constant now_count : natural := std.env.GetVhdlAssertCount(warning);
    begin
      if now_count - before /= added then
        report what & ": " & integer'image(now_count - before)
          & " warnings, expected " & integer'image(added) severity error;
        ok := false;
      end if;
      before := now_count;
    end procedure;
    procedure check(value : boolean; what : string) is
    begin
      if not value then
        report "wrong result, expected " & what severity error;
        ok := false;
      end if;
    end procedure;
  begin
    s := to_signed(5, 4);
    u := to_unsigned(5, 4);
    before := std.env.GetVhdlAssertCount(warning);
    -- No result is truncated: no warning.
    q := s / 300;
    q := s rem 300;
    q := s mod 300;
    q := 300 rem s;
    q := 300 mod s;
    q := (-7) / s;
    check(q = to_signed(-1, 4), "q = -1");
    q := to_signed(-1, 4) mod (-100);
    uq := u / 300;
    check(uq = to_unsigned(0, 4), "uq = 0");
    uq := u rem 300;
    uq := u mod 300;
    uq := 300 rem u;
    uq := 300 mod u;
    uq := 14 / u;
    check(uq = to_unsigned(2, 4), "uq = 2");
    expect(0, "untruncated results");
    -- TO_SIGNED keeps its warning.
    q := to_signed(300, 4);
    expect(1, "TO_SIGNED(300, 4)");
    -- -100 / -1 = 100 needs 8 elements: "Quotient Truncated" (A.26).
    q := (-100) / to_signed(-1, 4);
    check(q = to_signed(4, 4), "q = 4");
    expect(1, "-100 / SIGNED -1");
    -- 100 / 1 = 100 (A.24).
    uq := 100 / to_unsigned(1, 4);
    check(uq = to_unsigned(4, 4), "uq = 4");
    expect(1, "100 / UNSIGNED 1");
    -- 5 mod -100 = -95: "Modulus Truncated" (A.37).
    q := s mod (-100);
    check(q = to_signed(-7, 4), "q = -7");
    expect(1, "SIGNED 5 mod -100");
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== d_object_subtype_attributes ====
-- Subtype attributes of an object prefix (IEEE 1076-2019 16.2.2, 16.2.3):
-- O'SUBTYPE is the object's fully constrained subtype (an unconstrained
-- formal takes the actual's range); O'INDEX is the index subtype
-- constrained by the object's range; O'ELEMENT the element subtype; a
-- selected record element prefix denotes the element's subtype (8.3).
library ieee;
use ieee.std_logic_1164.all;

entity d_object_subtype_attributes is
end entity;

architecture a of d_object_subtype_attributes is
    type pair is record
        tag : bit;
        data : std_logic_vector(5 downto 2);
    end record;

    -- An unconstrained formal: x'subtype and x'index take the actual's range.
    function reversed (x : integer_vector) return integer_vector is
        subtype idx is x'index;
        variable result : x'subtype;
        variable j : idx := x'right;
    begin
        for i in x'range loop
            result(j) := x(i);
            if j /= x'left then
                if x'ascending then
                    j := idx'pred(j);
                else
                    j := idx'succ(j);
                end if;
            end if;
        end loop;
        return result;
    end function;
begin
    process
        variable v : std_logic_vector(3 downto 0) := "1010";
        subtype vi is v'index;
        variable k : vi := 1;
        variable w : integer_vector(1 to 3) := (4, 5, 6);
        subtype wi is w'index;
        variable m : wi := 2;
        variable e : v'element := 'H';
        variable c : v'subtype := v;
        variable p : pair := ('1', "0110");
        variable d : p.data'subtype := p.data;
        constant q : integer_vector(4 to 6) := (7, 8, 9);
        variable s : q'subtype;
    begin
        assert v(k) = '1' report "v(k)" severity failure;
        assert w(m) = 5 report "w(m)" severity failure;
        assert vi'low = 0 and vi'high = 3 report "v'index range" severity failure;
        assert wi'low = 1 and wi'high = 3 report "w'index range" severity failure;
        assert e = 'H' report "v'element" severity failure;
        assert c'left = 3 and c'right = 0 and c = "1010" report "v'subtype" severity failure;
        assert d'left = 5 and d'right = 2 and d = "0110" report "p.data'subtype" severity failure;
        s := reversed(q);
        assert s'left = 4 and s'right = 6 report "reversed range" severity failure;
        assert s = (9, 8, 7) report "reversed" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== bf_vhdl_2019_out_formal_range_names_earlier_formal ====
-- From VHDL-2019 a formal's subtype may name an earlier formal of its list
-- (IEEE 1076-2019 6.5.6.1). An out variable formal the procedure does not
-- assign copies back its subtype's leftmost value (14.6 b) 5), 6.4.2.3),
-- which each call's formals give.
entity bf_vhdl_2019_out_formal_range_names_earlier_formal is
end entity;

architecture sim of bf_vhdl_2019_out_formal_range_names_earlier_formal is
  type col is (red, green, blue, black, white);
  type iv is array (natural range <>) of integer;
  procedure q1(n : integer; o : out integer range n to 100) is begin end procedure;
  procedure q2(n : integer; o : out integer range n + 1 to 100) is begin end procedure;
  procedure q3(c : col; e : out col range c to white) is begin end procedure;
  procedure q4(a : iv; o : out integer range a'range) is begin end procedure;
  procedure q5(n : integer; o : out integer range 100 downto n) is begin end procedure;
begin
  process
    variable x : integer := -1;
    variable e : col := red;
    variable arr : iv(7 to 9) := (others => 0);
  begin
    q1(5, x);
    assert x = 5 report "q1(5) = " & integer'image(x) severity failure;
    q1(9, x);
    assert x = 9 report "q1(9) = " & integer'image(x) severity failure;
    q2(5, x);
    assert x = 6 report "q2(5) = " & integer'image(x) severity failure;
    q3(blue, e);
    assert e = blue report "q3(blue) = " & col'image(e) severity failure;
    q4(arr, x);
    assert x = 7 report "q4(7 to 9) = " & integer'image(x) severity failure;
    q5(3, x);
    assert x = 100 report "q5(3) = " & integer'image(x) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
-- nvc 1.x --std=2019 (12-19): keeps each actual (-1, red), against 14.6 b) 5).


-- ==== bf_vhdl_2019_out_formal_range_names_formal_attribute ====
-- From VHDL-2019 a formal's range may name an earlier formal (IEEE
-- 1076-2019 6.5.6.1); that range is the call's: 'LOW and 'SUBTYPE'LOW of
-- such a formal are its bounds for the call (16.2.2), and an unassigned
-- out formal whose range names them starts at its left bound (6.4.2.3,
-- 14.6 b) 5)).
entity bf_vhdl_2019_out_formal_range_names_formal_attribute is
end entity;

architecture sim of bf_vhdl_2019_out_formal_range_names_formal_attribute is
  procedure k(n : integer; o : out integer range n to 100;
              p : out integer range o'subtype'low to 100;
              q : out integer range o'low + 1 to 100; assign : boolean) is
  begin
    if assign then
      o := 50;
      p := 60;
      q := 70;
    end if;
  end procedure;
begin
  process
    variable x, y, z : integer := 0;
  begin
    k(10, x, y, z, true);
    assert x = 50 and y = 60 and z = 70 report "assigned" severity failure;
    k(10, x, y, z, false);
    assert x = 10 and y = 10 and z = 11
      report "unassigned: " & to_string(x) & " " & to_string(y) & " " & to_string(z)
      severity failure;
    k(-3, x, y, z, false);
    assert x = -3 and y = -3 and z = -2 report "second call" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl2019_physical_64 ====
-- IEEE 1076-2019 5.2.3.1: INTEGER covers -(2**63) to (2**63)-1 at least;
-- 5.2.4.1: a physical type's range may be any range within those bounds.
entity physical_64_2019 is
end entity;

architecture sim of physical_64_2019 is
  type distance is range -(2**62) to 2**62
    units
      um;
      mm = 1000 um;
      km = 1000000 mm;
    end units;
  constant far : distance := 4000000 km;
  signal s : distance := 0 um;
begin
  check : process
    variable failures : natural := 0;
  begin
    s <= far + 1 um;
    wait for 1 ns;
    if s /= 4000000000000001 um then
      failures := failures + 1;
    end if;
    if distance'pos(distance'high) /= 2**62 then
      failures := failures + 1;
    end if;
    if far / 1 um /= 4000000000000000 then
      failures := failures + 1;
    end if;
    if integer'high /= 9223372036854775807 then
      failures := failures + 1;
    end if;
    if distance'image(far) /= "4000000000000000 um" then
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== d8_protected_body_region ====
-- IEEE 1076-2019 12.1, 5.6.2: a protected type declaration and its body form
-- one declarative region, so the body sees the private variables of the
-- declaration.
entity d8_protected_body_region is
end entity;

architecture test of d8_protected_body_region is
    type counter_t is protected
        private variable count : natural := 0;
        procedure bump;
        impure function get return natural;
    end protected;

    type counter_t is protected body
        procedure bump is
        begin
            count := count + 1;
        end procedure;
        impure function get return natural is
        begin
            return count;
        end function;
    end protected body;

    shared variable c : counter_t;
begin
    p1 : process is
    begin
        c.bump;
        c.bump;
        assert c.get = 2 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== k3_protected_variable_alias ====
-- IEEE 1076-2019 6.6.2, 4.2.2: an object alias of a protected shared
-- variable denotes that variable; a method selected from the alias
-- (`qa.bump`, `qa.get`) is the method of the variable the alias denotes.
entity k3_protected_variable_alias is
end entity;

architecture test of k3_protected_variable_alias is
    type counter_t is protected
        procedure bump;
        impure function get return natural;
    end protected;

    type counter_t is protected body
        variable count : natural := 0;
        procedure bump is
        begin
            count := count + 1;
        end procedure;
        impure function get return natural is
        begin
            return count;
        end function;
    end protected body;

    shared variable q : counter_t;
    alias qa is q;
begin
    p1 : process is
    begin
        q.bump;
        qa.bump;
        assert qa.get = 2 severity failure;
        assert q.get = 2 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_protected_body_local_package_20261128 ====
-- IEEE 1076-2019 5.6.3: a protected type body declarative item may be a
-- package declaration or a package body (4.7, 4.8); the package has its own
-- nested declarative region and its declarations are visible by selection
-- inside the body (12.3, 8.3). A method of the protected type reads the
-- package's constant and calls the package's function, so after two calls
-- of add(5) the counter holds 2 * (5 + 10) = 30 and scale returns 30 * 3.
-- Vivado xsim 2025.2.1 rejects a package in a protected type body; the
-- values are those the LRM rules above give.
entity vhdl_protected_body_local_package_20261128 is
end entity;

architecture sim of vhdl_protected_body_local_package_20261128 is
  type counter_t is protected
    procedure add(v : integer);
    impure function scaled return integer;
  end protected;
  type counter_t is protected body
    package lp is
      constant offset : integer := 10;
      function triple(v : integer) return integer;
    end package;
    package body lp is
      function triple(v : integer) return integer is
      begin
        return v * 3;
      end function;
    end package body;
    variable total : integer := 0;
    procedure add(v : integer) is
    begin
      total := total + v + lp.offset;
    end procedure;
    impure function scaled return integer is
    begin
      return lp.triple(total);
    end function;
  end protected body;
  shared variable counter : counter_t;
begin
  process
  begin
    counter.add(5);
    counter.add(5);
    assert counter.scaled = 90 report "FAIL: scaled" severity failure;
    report "scaled=" & integer'image(counter.scaled);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m43_psl_report_clause ====
-- IEEE 1850-2010 7.1.1, 7.1.4 (IEEE 1076-2019 11.5 NOTE 4): a PSL assert
-- directive is `assert Property [ report String ] ;` and a cover directive
-- `cover Sequence [ report String ] ;`. The report clause is no part of
-- the property: an assertion holds or fails by its property alone, with or
-- without a report clause. Here every property holds, so no assertion
-- fails (STD.ENV.PslAssertFailed stays FALSE, 16.6) and the covers are
-- covered. Vivado xsim has no native VHDL PSL: values from the LRM.
-- The report String is parsed and checked; displaying it as the failure
-- message is pending (typed PSL, BD2 m44).
use std.env.all;

entity m43_psl_report_clause is
end entity;

architecture a of m43_psl_report_clause is
  signal clk, x, y : bit := '0';
  -- psl default clock is rising_edge(clk);
begin
  -- psl chk1 : assert always (x = y) report "chk1 x /= y";
  -- psl chk2 : assert always (x = y);
  -- psl chk3 : assert always (x = y) report "chk3 " & "message";
  -- psl cov1 : cover {x = '1'} report "cov1 covered";
  process
  begin
    for i in 1 to 4 loop
      if i = 3 then
        x <= '1';
        y <= '1';
      end if;
      wait for 1 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
      wait for 4 ns;
    end loop;
    assert not PslAssertFailed report "FAIL an assertion failed" severity failure;
    assert PslIsCovered report "FAIL cov1 not covered" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_range_record_subtype ====
-- IEEE 1076-2019 5.3.3.2 and 16.2.3: the subtype `R'record` of a range
-- attribute is an implicit record type with elements left, right and
-- direction. The implicit declaration is in force at the subtype
-- declaration that names it (12.3).
entity d8_range_record_subtype is
end entity;

architecture a of d8_range_record_subtype is
  subtype rr is natural'range'record;
  constant r : rr := (left => 0, right => integer'high, direction => ascending);
begin
  process
  begin
    assert r.left = 0 and r.right = integer'high severity failure;
    assert r.direction = ascending severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_record_of_mirrors ====
-- IEEE 1076-2019 5.3.3, 16.12: a record element may be of a type of STD.REFLECTION.
use std.reflection.all;

entity bf_vhdl_record_of_mirrors is
end entity;

architecture sim of bf_vhdl_record_of_mirrors is
  type holder is record k : integer; c : type_class; end record;
  type linked is record k : integer; m : value_mirror; end record;
begin
  process
    variable i : integer := 7;
    variable m : value_mirror := i'reflect;
    variable h : holder;
    variable l : linked;
  begin
    h := (3, class_record);
    assert h.c = class_record and h.k = 3 report "class" severity failure;
    l.k := 4;
    assert l.m = null and l.k = 4 report "null" severity failure;
    l.m := m;
    assert l.m /= null and l.m = m report "mirror" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_record_conversion_2019_20261126 ====
-- IEEE 1076-2019 9.3.6: two record types are closely related when each
-- element has a matching element (9.2.3: the same simple name) in the other
-- type with closely related types; the conversion gives each element of the
-- result the value of the matching element of the operand. Expected values
-- from the LRM, not verified on a commercial simulator (Vivado xsim
-- 2025.2.1 does not implement record conversion, VRFC 10-3167).
entity vhdl_record_conversion_2019_20261126 is
end entity;

architecture sim of vhdl_record_conversion_2019_20261126 is
    type r1 is record
        a : integer;
        b : bit;
        c : bit_vector(3 downto 0);
    end record;
    type r2 is record
        c : bit_vector(3 downto 0);
        a : integer;
        b : bit;
    end record;
begin
    test : process
        variable x : r1 := (a => 17, b => '1', c => "1001");
        variable y : r2;
        variable z : r1;
    begin
        y := r2(x);
        assert y.a = 17 and y.b = '1' and y.c = "1001"
            report "r2(x) gave " & integer'image(y.a) & " " & bit'image(y.b)
                & " " & to_string(y.c)
            severity failure;
        y.a := -4;
        z := r1(y);
        assert z.a = -4 and z.b = '1' and z.c = "1001"
            report "r1(y) gave " & integer'image(z.a) & " " & bit'image(z.b)
                & " " & to_string(z.c)
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_record_element_collision_mode_view_20261128 ====
-- IEEE 1076-2019 6.5.2, 15.4.3: a mode view element names the record
-- element whose identifier it writes. f and \F\ are two elements of
-- different types and widths (f : integer, \F\ : a 5-element
-- std_logic_vector); the view gives f mode out and \F\ mode in. The
-- leaf drives f from \F\ (the count of '1' elements plus 100); a middle
-- level passes its view port on to the leaf's (6.5.6.3), and the top
-- drives \F\ and reads f back.
-- One assertion per form. Vivado xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_mode_view_pkg is
  type bus_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
  view leaf_v of bus_t is
    f : out;
    \F\ : in;
  end view;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_mode_view_pkg.all;
entity vhdl_record_element_collision_mode_view_leaf is
  port (p : view leaf_v);
end entity;
architecture rtl of vhdl_record_element_collision_mode_view_leaf is
begin
  process (p.\F\)
    variable n : integer;
  begin
    n := 0;
    for k in p.\F\'range loop
      if p.\F\(k) = '1' then
        n := n + 1;
      end if;
    end loop;
    p.f <= 100 + n;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_mode_view_pkg.all;
entity vhdl_record_element_collision_mode_view_mid is
  port (q : view leaf_v);
end entity;
architecture rtl of vhdl_record_element_collision_mode_view_mid is
begin
  u : entity work.vhdl_record_element_collision_mode_view_leaf port map (p => q);
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_mode_view_pkg.all;
entity vhdl_record_element_collision_mode_view_20261128 is
end entity;
architecture sim of vhdl_record_element_collision_mode_view_20261128 is
  signal s, t : bus_t;
begin
  u1 : entity work.vhdl_record_element_collision_mode_view_leaf port map (p => s);
  u2 : entity work.vhdl_record_element_collision_mode_view_mid port map (q => t);
  process
  begin
    s.\F\ <= "10110";
    t.\F\ <= "11111";
    wait for 1 ns;
    assert s.f = 103 report "FAIL: view leaf s.f" severity failure;
    assert s.\F\ = "10110" report "FAIL: view leaf s.\F\" severity failure;
    assert t.f = 105 report "FAIL: view through mid t.f" severity failure;
    assert t.\F\ = "11111" report "FAIL: view through mid t.\F\" severity failure;
    report "s.f=" & integer'image(s.f) & " t.f=" & integer'image(t.f);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_2019_recursive_formal_range_names_formal ====
-- A formal whose range names an earlier formal (IEEE 1076-2019 6.5.6.1)
-- has each call's range: a recursive call does not change the caller's
-- (14.6). Its bounds are evaluated once per call, an impure function in
-- them too.
entity bf_vhdl_2019_recursive_formal_range_names_formal is
end entity;

architecture sim of bf_vhdl_2019_recursive_formal_range_names_formal is
  procedure down(n : integer; d : integer; o : out integer range n to 100) is
    variable inner : integer;
  begin
    if d > 0 then
      down(n + 1, d - 1, inner);
    end if;
    o := n;
  end procedure;
  function low_of(n : integer; d : integer; x : integer range n to 1000) return integer is
    variable inner : integer := 0;
  begin
    if d > 0 then
      inner := low_of(n + 1, d - 1, x);
    end if;
    return x'subtype'low * 10 + inner;
  end function;
begin
  process
    variable r : integer;
    variable calls : integer := 0;
    impure function counted(v : integer) return integer is
    begin
      calls := calls + 1;
      return v;
    end function;
    procedure once(n : integer; x : in integer range counted(n) to 100) is
    begin
    end procedure;
  begin
    down(10, 3, r);
    assert r = 10 report "recursive out: " & integer'image(r) severity failure;
    assert low_of(1, 1, 50) = 30 report "recursive 'subtype'low: " & integer'image(low_of(1, 1, 50)) severity failure;
    once(5, 7);
    assert calls = 1 report "bound evaluations: " & integer'image(calls) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_reflection_index_conversion ====
-- IEEE 1076-2019 9.3.6, 16.12: INDEX of the compiler-served STD.REFLECTION is
-- an integer type; `index(1)` is a type conversion to it, whose mark has no
-- HIR declaration (a member of a served package).
use std.reflection.all;

entity d8_reflection_index_conversion is
end entity;

architecture test of d8_reflection_index_conversion is
begin
    process
        variable i : index;
    begin
        i := index(-1);
        assert i = -1 report "FAIL: index(-1)" severity failure;
        i := index(3);
        assert i = 3 report "FAIL: index(3)" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== k3_reflection_method_operators ====
-- IEEE 1076-2019 5.6.2, 9.3.4, 16.12: a method of a protected type (of a
-- STD.REFLECTION mirror's too) called with actuals, positional or named, or
-- without actuals where its formal has a default, is a function call in
-- every expression context: an operand of a predefined operator, the
-- expression of an assignment, a condition and an actual. A mirror of a
-- STD.STANDARD type has that type's class (BIT, BOOLEAN and CHARACTER are
-- enumeration types, REAL a floating type, TIME a physical type, 16.3), and
-- TO_STRING of a TYPE_CLASS value is its literal (5.7).
use std.reflection.all;

entity k3_reflection_method_operators is
end entity;

architecture a of k3_reflection_method_operators is
  type pair_t is record
    first  : integer;
    second : bit;
    third  : real;
    fourth : boolean;
    fifth  : time;
    sixth  : character;
  end record;
  type matrix_t is array (1 to 3, 0 to 4) of integer;

  type counter_t is protected
    procedure inc;
    impure function get return integer;
    impure function get (step : integer) return integer;
  end protected;
  type counter_t is protected body
    variable n : integer := 0;
    procedure inc is
    begin
      n := n + 1;
    end procedure;
    impure function get return integer is
    begin
      return n;
    end function;
    impure function get (step : integer) return integer is
    begin
      return n + step;
    end function;
  end protected body;

  shared variable c : counter_t;
  shared variable q : counter_t;

  function twice (x : index) return index is
  begin
    return 2 * x;
  end function;
begin
  process
    variable st  : subtype_mirror;
    variable rs  : record_subtype_mirror;
    variable asm : array_subtype_mirror;
    variable esm : enumeration_subtype_mirror;
    variable ev  : enumeration_value_mirror;
    variable ps  : physical_subtype_mirror;
    variable k   : index;
  begin
    -- Methods of a protected type, overloaded with and without actuals.
    c.inc;
    c.inc;
    q.inc;
    q.inc;
    assert c.get = 2 and q.get = 2 report "get" severity failure;
    assert c.get(1) = 3 report "get(1)" severity failure;
    assert c.get(step => 2) = 4 report "get(step => 2)" severity failure;

    -- LENGTH, LEFT, RIGHT and ASCENDING (idx : DIMENSION := 1).
    st := matrix_t'reflect;
    asm := st.to_array;
    assert asm.length(1) = 3 report "length(1)" severity failure;
    assert asm.length(idx => 2) = 5 report "length(idx => 2)" severity failure;
    assert asm.length = 3 report "length" severity failure;
    k := asm.length(2);
    assert k = 5 report "k := length(2)" severity failure;
    assert twice(asm.length(1)) = 6 report "actual" severity failure;
    if not asm.ascending(2) then
      report "ascending(2)" severity failure;
    end if;
    assert asm.left(2) = 0 and asm.right(2) = 4 report "left/right" severity failure;

    -- The classes of record elements of STD.STANDARD types.
    st := pair_t'reflect;
    rs := st.to_record;
    st := rs.element_subtype(0);
    assert st.get_type_class = class_integer report "integer class" severity failure;
    assert to_string(st.get_type_class) = "class_integer"
      report "to_string(class_integer)" severity failure;
    st := rs.element_subtype(element_idx => 1);
    assert st.get_type_class = class_enumeration report "bit class" severity failure;
    assert to_string(st.get_type_class) = "class_enumeration"
      report "to_string(class_enumeration)" severity failure;
    esm := st.to_enumeration;
    assert esm.length = 2 report "bit length" severity failure;
    ev := esm.enumeration_literal(1);
    assert ev.image = "'1'" report "bit literal image" severity failure;
    st := rs.element_subtype("third");
    assert st.get_type_class = class_floating report "real class" severity failure;
    st := rs.element_subtype(3);
    assert st.get_type_class = class_enumeration report "boolean class" severity failure;
    st := rs.element_subtype(4);
    assert st.get_type_class = class_physical report "time class" severity failure;
    ps := st.to_physical;
    assert ps.unit_name(2) = "ns" report "time unit_name" severity failure;
    assert ps.scale(2) = 1000000 report "time scale" severity failure;
    st := rs.element_subtype(5);
    assert st.get_type_class = class_enumeration report "character class" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k3_reflection_methods ====
-- IEEE 1076-2019 16.2.2, 16.12: T'REFLECT yields a subtype mirror of T and
-- O'REFLECT a value mirror of O's value; the mirror methods (STD.REFLECTION)
-- are chosen by the mirror's type, whatever their spelling's letter case.
use std.reflection.all;
entity k3_reflection_methods is
end entity;

architecture a of k3_reflection_methods is
  type pair_t is record
    first  : integer;
    second : bit;
  end record;
  type arr_t is array (1 to 3) of integer;
  type dist_t is range 0 to 1000 units um; mm = 1000 um; end units;
  type colour_t is (red, green, blue);
  subtype small_t is integer range 2 to 9;
begin
  process
    variable p   : pair_t := (5, '1');
    variable c   : colour_t := green;
    variable n   : small_t := 7;
    variable st  : subtype_mirror;
    variable vm  : value_mirror;
    variable rs  : record_subtype_mirror;
    variable rv  : record_value_mirror;
    variable asm : array_subtype_mirror;
    variable ps  : physical_subtype_mirror;
    variable iv  : integer_value_mirror;
    variable ism : integer_subtype_mirror;
    variable ev  : enumeration_value_mirror;
    variable esm : enumeration_subtype_mirror;
    variable k   : index;  -- LENGTH returns INDEX, a type of its own (16.12)
  begin
    st := pair_t'reflect;
    rs := st.to_record;
    assert rs.simple_name = "pair_t" report "simple_name" severity failure;
    assert rs.Element_Name(1) = "second" report "element_name" severity failure;
    assert rs.length = 2 report "record length" severity failure;
    st := rs.element_subtype(0);
    assert st.get_type_class = class_integer
      report "record element_subtype" severity failure;

    vm := p'reflect;
    rv := vm.to_record;
    vm := rv.get(0);
    iv := vm.TO_INTEGER;
    assert iv.value = 5 report "record get" severity failure;

    st := arr_t'reflect;
    asm := st.to_array;
    assert asm.dimensions = 1 report "dimensions" severity failure;
    k := asm.length(1);
    assert k = 3 report "array length" severity failure;
    st := asm.element_subtype;
    assert st.get_type_class = class_integer
      report "array element_subtype" severity failure;

    st := dist_t'reflect;
    ps := st.to_physical;
    assert ps.unit_name(1) = "mm" report "unit_name" severity failure;
    assert ps.scale(1) = 1000 report "scale" severity failure;

    st := small_t'reflect;
    ism := st.to_integer;
    iv := ism.left;
    assert iv.value = 2 report "left" severity failure;
    iv := ism.right;
    assert iv.value = 9 report "right" severity failure;
    assert ism.ascending report "ascending" severity failure;
    vm := n'reflect;
    iv := vm.to_integer;
    assert iv.value = 7 report "integer value" severity failure;

    vm := c'reflect;
    ev := vm.to_enumeration;
    assert ev.pos = 1 report "enumeration pos" severity failure;
    assert ev.image = "green" report "enumeration image" severity failure;
    esm := ev.get_subtype_mirror;
    assert esm.simple_name = "colour_t" report "enumeration subtype" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_return_identifier_length ====
-- IEEE 1076-2019 4.2.1: the return identifier of a function denotes the
-- subtype the call's context gives its result, so `return_value'length` is
-- the length of the target the call is assigned to (here 8), and the
-- numeric_std TO_UNSIGNED of it has no length of its own before the call.
library ieee;
use ieee.numeric_std.all;

entity d8_return_identifier_length is
end entity;

architecture tb of d8_return_identifier_length is
begin
  main: process
    function meaning_of_life return return_value of unsigned is
    begin
      return to_unsigned(42, return_value'length);
    end function;

    variable the_answer : unsigned(7 downto 0);
    variable wide : unsigned(11 downto 0);
  begin
    the_answer := meaning_of_life;
    assert the_answer = 42 severity failure;
    wide := meaning_of_life;
    assert wide = 42 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
