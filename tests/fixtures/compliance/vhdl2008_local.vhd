-- fsim: top=bf_vhdl_line_dereference_constant_after_deallocate(sim) top=bf_vhdl_line_dereference_result_bounds(sim) top=bf_vhdl_line_slice_assignment(sim) top=m41_line_designated_object_bounds(test) top=bf_vhdl_local_row_ranges top=bf_vhdl_local_rows_from_formals top=k1_local_packages(a) top=vhdl_local_package_architecture_process(a) top=vhdl_local_package_instance_variables(t) top=vhdl_local_package_protected_shared_20261128(sim) top=vhdl_local_package_variables(a) top=vhdl_local_string_result_fallback_controls(sim) top=vhdl_local_string_result_shape_controls(sim) top=bf_vhdl_logic_conditions_everywhere top=bf_vhdl_logic_conversion_runtime_length(t) top=bf_vhdl_logical_chain_runtime_slices(sim) top=bf_vhdl_logical_operations_of_runtime_range_slices(sim) top=e7_logical_scalar_constant_bounds(test) top=logical_array_rank_controls(rtl) top=be_r5_vhdl_long_slice_inout_actual(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_line_dereference_constant_after_deallocate ====
--
-- A constant of the unconstrained STRING subtype initialized by the object
-- a LINE designates has that object's index range (IEEE 1076-2008 6.4.2.2,
-- 9.3.7), kept after the LINE is deallocated or written again.
use std.textio.all;

entity bf_vhdl_line_dereference_constant_after_deallocate is
end entity;

architecture sim of bf_vhdl_line_dereference_constant_after_deallocate is
  constant src : string(1 to 8) := "abcdefgh";
  constant dsrc : string(9 downto 6) := "wxyz";

  impure function described(ascending : boolean) return string is
    variable l : line;
    impure function take return string is
      constant kept : string := l.all;
    begin
      deallocate(l);
      return integer'image(kept'left) & "," & integer'image(kept'right)
        & " " & kept;
    end function;
  begin
    if ascending then
      l := new string'(src(3 to 5));
    else
      l := new string'(dsrc);
    end if;
    return take;
  end function;

  function bounds_of(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right) & " " & s;
  end function;

  procedure check(tag, got, want : string; ok : inout boolean) is
  begin
    if got /= want then
      report tag & ": got " & got & ", want " & want severity error;
      ok := false;
    end if;
  end procedure;

  procedure rewritten(variable l : inout line; ok : inout boolean) is
    constant c : string := l.all;
  begin
    deallocate(l);
    l := new string'(src(6 to 8));
    check("procedure", bounds_of(c), "2,4 bcd", ok);
    check("line", bounds_of(l.all), "6,8 fgh", ok);
  end procedure;
begin
  process
    variable ok : boolean := true;
    variable l : line;
  begin
    check("ascending", described(true), "3,5 cde", ok);
    check("descending", described(false), "9,6 wxyz", ok);
    l := new string'(src(2 to 4));
    rewritten(l, ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_line_dereference_result_bounds ====
-- The object a LINE designates has the index range its allocator gave
-- (9.3.7), also as the value of a function's return statement: the
-- result has that range (6.4.2.2, 16.2), not 1 to its length.
library std;
use std.textio.all;

entity bf_vhdl_line_dereference_result_bounds is
end entity;

architecture sim of bf_vhdl_line_dereference_result_bounds is
  function get(s : string) return string is
    variable l : line;
  begin
    l := new string'(s);
    return l.all;
  end function;
  function get_qualified(s : string) return string is
    variable l : line;
  begin
    l := new string'(s);
    return string'(l.all);
  end function;
  function get_slice(s : string) return string is
    variable l : line;
  begin
    l := new string'(s);
    return l.all(l'left to l'right);
  end function;
  impure function get_copy(s : string) return string is
    variable l, m : line;
  begin
    l := new string'(s);
    m := l;
    return m.all;
  end function;
  function bounds(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right) & " " & s;
  end function;
begin
  process
    variable vo : string(3 to 7) := "abcde";
    variable vd : string(9 downto 6) := "wxyz";
    variable ok : boolean := true;
    procedure check(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got " & got & " want " & want severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check("object", bounds(get(vo)), "3,7 abcde");
    check("slice actual", bounds(get(vo(4 to 5))), "4,5 bc");
    check("literal", bounds(get("abc")), "1,3 abc");
    check("descending", bounds(get(vd)), "9,6 wxyz");
    check("qualified", bounds(get_qualified(vo)), "3,7 abcde");
    check("slice of designated", bounds(get_slice(vo)), "3,7 abcde");
    check("copied LINE", bounds(get_copy(vo)), "3,7 abcde");
    check("attribute of call", integer'image(get(vo)'left), "3");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_line_slice_assignment ====
-- An assignment to a slice of a LINE's designated STRING (IEEE 1076-2008
-- 8.5, 10.6.2.1) replaces only the elements the slice selects: written
-- through `.all` or implicitly (8.3), by a static, run-time or
-- range-attribute range, in a string whose range does not start at 1.
library std;
use std.textio.all;

entity bf_vhdl_line_slice_assignment is
end entity;

architecture sim of bf_vhdl_line_slice_assignment is
  function mk(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
  function zs(n : natural) return string is
    variable a : string(1 to n) := (others => 'Z');
  begin
    return a;
  end function;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got '" & got & "', expected '" & want & "'"
          severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure by_range(tag : string; x : string) is
      variable l : line := new string'("abcde");
      variable want : string(1 to 5) := "abcde";
    begin
      for i in x'range loop
        want(i) := 'Z';
      end loop;
      l.all(x'range) := zs(x'length);
      expect(tag, l.all, want);
    end procedure;
    variable l : line;
    variable k : integer := 2;
    variable vx : string(2 to 4);
    constant s : string(1 to 5) := "abcde";
  begin
    l := new string'("abcde");
    l.all(2 to 4) := "PQR";
    expect("static .all", l.all, "aPQRe");
    l(1 to 2) := "XY";
    expect("static implicit", l.all, "XYQRe");
    l.all(k + 2 to k + 3) := "uv";
    expect("run-time", l.all, "XYQuv");
    l.all(vx'range) := "123";
    expect("variable range", l.all, "X123v");
    l.all(3 to 2) := "";
    expect("null", l.all, "X123v");
    by_range("formal range", vx);
    by_range("function-result range", mk(3, 4));
    l := new string'(s(2 to 4));
    l.all(3 to 4) := "XY";
    expect("from 2", l.all, "bXY");
    expect("from 2 left", integer'image(l'left), "2");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m41_line_designated_object_bounds ====
-- IEEE 1076-2008 9.3.7, 9.3.5, 5.3.2.2, 16.4: an allocator creates an
-- object with the bounds of its qualified expression or subtype
-- indication; a LINE value designates that object, so 'LEFT, 'RIGHT,
-- 'HIGH, 'ASCENDING and indexing of the designated STRING use its own
-- index range, through procedure formals and function results too.
-- Values verified on Vivado xsim 2025.2.1.
use std.textio.all;

entity m41_line_designated_object_bounds is
end entity;

architecture test of m41_line_designated_object_bounds is
    function mk(n : integer) return string is
        variable r : string(5 to 4 + n);
    begin
        for i in r'range loop
            r(i) := character'val(96 + i);
        end loop;
        return r;
    end function;

    procedure p(l : inout line; s : string) is
    begin
        l := new string'(s);
    end procedure;

    procedure q(l : inout line; left : out integer; ascending : out boolean) is
    begin
        left := l'left;
        ascending := l'ascending;
    end procedure;

    function f(n : integer) return line is
        variable r : line;
    begin
        r := new string'(mk(n));
        assert r'left = 5 report "f local left" severity failure;
        return r;
    end function;
begin
    process
        variable l : line;
        variable n : integer := 3;
        variable s : string(9 downto 7) := "xyz";
        variable left : integer;
        variable ascending : boolean;
        variable count : integer := 0;
    begin
        l := new string'(mk(n));
        assert l'left = 5 and l'right = 7 report "mk bounds" severity failure;
        assert l(6) = 'f' report "mk element" severity failure;
        p(l, s);
        assert l'left = 9 and not l'ascending report "p bounds" severity failure;
        assert l(8) = 'y' report "p element" severity failure;
        q(l, left, ascending);
        assert left = 9 and not ascending report "q bounds" severity failure;
        l := f(n);
        assert l'left = 5 and l'right = 7 report "f bounds" severity failure;
        l := new string(4 downto 1);
        assert l'left = 4 and not l'ascending report "range bounds" severity failure;
        l := new string'(s(8 downto 7));
        assert l'left = 8 and not l'ascending and l'high = 8
            report "slice bounds" severity failure;
        for i in l'range loop
            count := count + 1;
            assert (i = 8 and l(i) = 'y') or (i = 7 and l(i) = 'z')
                report "slice element" severity failure;
        end loop;
        assert count = 2 report "slice count" severity failure;
        assert l.all = "yz" and l(8 downto 8) = "y" report "slice value" severity failure;
        report "L " & integer'image(l'left) & " " & l.all;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== bf_vhdl_local_row_ranges ====
-- A local array of arrays takes the range, and the direction, of a formal and of its rows (IEEE 1076-2008 5.3.2.2,
-- 6.4.2.4, 16.2.3).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_local_row_ranges is end entity;
architecture sim of bf_vhdl_local_row_ranges is
  type rows is array (natural range <>) of std_logic_vector;
  procedure check(e : in rows; descending_array, descending_row : in boolean) is
    variable a : rows(e'range)(e(e'low)'range);
    variable b : rows(0 to 1)(e(e'low)'reverse_range);
    variable c : rows(e'reverse_range)(e'element'range);
    variable d : rows(e'range)(7 downto 0);
    variable s : std_logic_vector(e(e'low)'range);
  begin
    assert a'ascending /= descending_array and a(a'low)'ascending /= descending_row severity failure;
    assert b(0)'ascending = descending_row severity failure;
    assert c'ascending = descending_array and c(c'low)'ascending /= descending_row severity failure;
    assert s'ascending /= descending_row severity failure;
    assert a'left = e'left and a(a'low)'left = e(e'low)'left and a(a'low)'right = e(e'low)'right severity failure;
    for i in e'range loop
      a(i) := not e(i);
    end loop;
    d := a;
    s := (others => '1');
    for i in e'range loop
      assert a(i) = not e(i) and d(i) = not e(i) severity failure;
      for j in e(i)'range loop
        assert a(i)(j) = not e(i)(j) severity failure;
      end loop;
    end loop;
    a(a'low) := (others => '0');
    assert a(a'low) = x"00" and s = x"ff" severity failure;
  end procedure;
  function slice_rows(n : natural) return rows is
    variable result : rows(n downto 1)(n + 4 downto n - 3) := (others => x"5a");
  begin
    return result;
  end function;
begin
  process
    constant up : rows(0 to 1)(0 to 7) := (x"03", x"05");
    constant down : rows(4 downto 3)(7 downto 0) := (x"13", x"a5");
    constant mixed : rows(0 to 1)(9 downto 2) := (x"71", x"0f");
  begin
    check(up, false, false);
    check(down, true, true);
    check(mixed, false, true);
    check((x"03", x"05"), false, false);
    check(slice_rows(3), true, true);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_local_rows_from_formals ====
-- IEEE 1076-2008 5.3.2.2, 9.3.3.3, 10.6.2.1: a local array of arrays whose element index range comes from a formal
-- takes aggregates of whole rows, as its initial value and by assignment, for each call's own ranges.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_local_rows_from_formals is
end entity;

architecture sim of bf_vhdl_local_rows_from_formals is
  type rows is array (natural range <>) of std_logic_vector;
  type lists is array (natural range <>) of integer_vector;
  signal s : std_logic_vector(2 downto 0) := "010";

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & ", expected " & want severity failure;
  end procedure;

  procedure filled(constant a : in std_logic_vector; constant m : in natural; constant want : in string) is
    variable v : rows(0 to m)(a'range) := (others => a);
  begin
    check(integer'image(v'length) & to_string(v(0)) & to_string(v(m)), want);
    v(m)(a'left) := '-';
    check(to_string(v(0)(a'left)) & to_string(v(m)(a'left)), to_string(a(a'left)) & "-");
    v := (others => a);
    check(to_string(v(m)), to_string(a));
  end procedure;

  procedure placed(constant a, b : in std_logic_vector; constant want : in string) is
    variable one : rows(0 to 0)(a'range) := (0 => a);
    variable v : rows(1 to 3)(a'range) := (a, b, a);
    variable w : rows(3 downto 1)(a'range) := (a, b, a);
  begin
    v := (2 => a, others => b);
    check(to_string(v(1)) & to_string(v(2)) & to_string(v(3)) & to_string(one(0)), want);
    v := (v(2), v(1), v(1));
    check(to_string(v(1)) & to_string(v(2)), to_string(a) & to_string(b));
    w := (3 => b, 2 => a, 1 => b);
    check(to_string(w(3)) & to_string(w(2)) & to_string(w(1)), to_string(b) & to_string(a) & to_string(b));
    v := (1 to 2 => a, 3 => b);
    check(to_string(v(1)) & to_string(v(2)) & to_string(v(3)), to_string(a) & to_string(a) & to_string(b));
  end procedure;

  procedure of_signal(signal x : in std_logic_vector; constant m : in natural) is
    variable v : rows(0 to m)(x'range) := (others => x);
    variable u : rows(0 to m)(x'range);
  begin
    v(1)(x'left) := '1';
    u(1) := x;
    check(to_string(v(0)) & to_string(v(1)) & to_string(u(1)) & to_string(u(0)), "010110010UUU");
  end procedure;

  procedure integers(constant values : in integer_vector; constant want : in integer) is
    variable v : lists(0 to 0)(values'range) := (0 => values);
  begin
    assert v(0)(values'right) = want and v(0)'length = values'length severity failure;
  end procedure;
begin
  process
  begin
    for pass in 1 to 2 loop
      filled("0101", 2, "301010101");
      filled("01", 4, "50101");
      placed("011", "100", "100011100011");
      placed("1", "0", "0101");
      of_signal(s, 2);
      integers((4, 5, 6), 6);
      integers((1 => 9), 9);
      wait for 1 ns;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k1_local_packages ====
-- Package declarations and bodies as declarative items (IEEE 1076-2008 4.7,
-- 4.8): of a package and its body, and of a block statement (11.2). Each is
-- a declaration of its enclosing region with a region of its own, denoted
-- by an expanded name (8.3) or made visible by a use clause (12.4); its body
-- completes its subprograms (4.8). A generic one is an uninstantiated
-- package (4.9), instantiated at library level, in an architecture, and in
-- the block that declares it (the template precedes its instantiation).
-- A use clause of a local package's declarative part applies within that
-- package's region (12.4), one of an enclosing process within the process.
package k1_outer is
    constant base : integer := 3;
    package inner is
        constant c : integer := base + 2;
        function twice(x : integer) return integer;
    end package;
    package gen is
        generic (w : positive := 4);
        constant width : integer := w * 2;
        function scaled(x : integer) return integer;
    end package;
end package;

package body k1_outer is
    package body inner is
        function twice(x : integer) return integer is
        begin
            return 2 * x;
        end function;
    end package body;
    package body gen is
        function scaled(x : integer) return integer is
        begin
            return x * w;
        end function;
    end package body;
end package body;

package k1_g5 is new work.k1_outer.gen generic map (w => 5);

package k1_g4 is new work.k1_outer.gen;

entity k1_local_packages is
end entity;

architecture a of k1_local_packages is
    package g7 is new work.k1_outer.gen generic map (w => 7);
begin
    process
        use work.k1_outer.inner.all;
    begin
        assert c = 5 report "inner constant" severity failure;
        assert twice(c) = 10 report "inner function" severity failure;
        assert work.k1_outer.inner.twice(4) = 8 report "expanded name" severity failure;
        assert work.k1_g5.width = 10 report "library instance constant" severity failure;
        assert work.k1_g5.scaled(3) = 15 report "library instance body" severity failure;
        assert work.k1_g4.width = 8 report "default generic" severity failure;
        assert g7.width = 14 report "local instance constant" severity failure;
        assert g7.scaled(2) = 14 report "local instance body" severity failure;
        wait;
    end process;

    b : block
        package counter is
            generic (step : integer);
            constant first : integer := step;
            function next_of(x : integer) return integer;
        end package;
        package body counter is
            function next_of(x : integer) return integer is
            begin
                return x + step;
            end function;
        end package body;
        package by3 is new counter generic map (step => 3);
        package plain is
            use work.k1_outer.inner.all;
            constant level : integer := twice(c) - 1;
        end package;
    begin
        process
        begin
            assert by3.first = 3 report "block instance constant" severity failure;
            assert by3.next_of(4) = 7 report "block instance body" severity failure;
            assert plain.level = 9 report "block package" severity failure;
            report "PASS";
            wait;
        end process;
    end block;
end architecture;


-- ==== vhdl_local_package_architecture_process ====
-- IEEE 1076-2008 4.7, 4.8: package declarations and package bodies are
-- declarative items of an architecture (3.3.2), a process statement
-- (11.3) and a subprogram body (4.3). Each is a declaration of the region
-- with its own nested region; its declarations are visible by selection
-- and through a use clause written in the region (12.3, 12.4), and it is
-- elaborated in declaration order (14.4.2). A package of a process or
-- subprogram may declare (non-shared) variables (4.7).
entity vhdl_local_package_architecture_process is
end entity;

architecture a of vhdl_local_package_architecture_process is
  package arch_pkg is
    constant base : integer := 10;
    function twice (x : integer) return integer;
  end package;
  package body arch_pkg is
    function twice (x : integer) return integer is
    begin
      return 2 * x;
    end function;
  end package body;
  use arch_pkg.all;
  constant from_arch : integer := twice(base);

  function nested_sum (n : integer) return integer is
    package sub_pkg is
      constant offset : integer := 3;
    end package;
  begin
    return n + sub_pkg.offset;
  end function;
begin
  process
    package proc_pkg is
      constant step : integer := 5;
      function bump (x : integer) return integer;
    end package;
    package body proc_pkg is
      function bump (x : integer) return integer is
      begin
        return x + step;
      end function;
    end package body;
    use proc_pkg.all;
    variable v : integer := bump(1);
  begin
    assert from_arch = 20 report "from_arch /= 20" severity failure;
    assert arch_pkg.twice(4) = 8 report "arch_pkg.twice(4) /= 8" severity failure;
    assert v = 6 report "v /= 6" severity failure;
    assert proc_pkg.bump(step) = 10 report "bump(step) /= 10" severity failure;
    assert nested_sum(4) = 7 report "nested_sum(4) /= 7" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
-- Vivado xsim 2025.2.1 (11-25): analyses, then XSIM 43-4187 "Vhdl 2008 Package Declaration in
-- Architecture Body ... not supported yet for simulation"; expected values are from the LRM.


-- ==== vhdl_local_package_instance_variables_20261125 ====
-- IEEE 1076-2008 4.9, 4.7, 4.8, 14.4.2.1, 14.6: a package instance declared in
-- a process is elaborated in its place in the declarative part, with the
-- declarations of its generic-mapped package and of the copy of its package
-- body; its (non-shared) variables are variables of the process, each
-- instance holding its own, initialized from its generic actuals, and they
-- keep their values between resumptions. An instance in an architecture
-- holds a protected shared variable and a signal of its own as well.
-- Expected values come from the LRM (Vivado xsim 2025.2.1 does not support a
-- package instantiation in an architecture body or process).
package shared_counter is
  generic (w : integer := 4);
  type counter is protected
    procedure bump;
    impure function get return integer;
  end protected;
  shared variable sv : counter;
  signal sg : integer := w + 1;
  constant gc : integer := w * 2;
end package;

package body shared_counter is
  type counter is protected body
    variable n : integer := w;
    procedure bump is begin n := n + 1; end procedure;
    impure function get return integer is begin return n; end function;
  end protected body;
end package body;

entity vhdl_local_package_instance_variables is end entity;

architecture t of vhdl_local_package_instance_variables is
  package ia is new work.shared_counter generic map (w => 7);
  package ib is new work.shared_counter generic map (w => 20);
begin
  arch_level : process
  begin
    ia.sv.bump;
    ib.sv.bump;
    ib.sv.bump;
    assert ia.sv.get = 8 report "ia.sv" severity failure;
    assert ib.sv.get = 22 report "ib.sv" severity failure;
    assert ia.sg = 8 and ib.sg = 21 report "initial sg" severity failure;
    assert ia.gc = 14 and ib.gc = 40 report "gc" severity failure;
    ia.sg <= 100;
    wait for 1 ns;
    assert ia.sg = 100 and ib.sg = 21 report "sg" severity failure;
    wait;
  end process;

  proc_level : process
    package gp is
      generic (init : integer);
      variable gv : integer := init;
      variable gw : integer := init * 2;
      constant gc : integer := init + 100;
      impure function next_b return integer;
    end package;
    package body gp is
      variable bv : integer := init + 1000;
      impure function next_b return integer is
      begin
        bv := bv + 1;
        return bv;
      end function;
    end package body;
    package ip is new gp generic map (init => 7);
    package iq is new gp generic map (init => 3);
    variable pass : natural := 0;
    variable b : integer;
  begin
    ip.gv := ip.gv + 1;
    iq.gw := iq.gw + ip.gv;
    b := ip.next_b;
    if pass = 0 then
      assert ip.gv = 8 report "ip.gv" severity failure;
      assert iq.gv = 3 report "iq.gv" severity failure;
      assert ip.gw = 14 report "ip.gw" severity failure;
      assert iq.gw = 14 report "iq.gw" severity failure;
      assert b = 1008 and iq.next_b = 1004 report "bv" severity failure;
      assert ip.gc = 107 and iq.gc = 103 report "gc" severity failure;
    else
      assert ip.gv = 9 report "ip.gv again" severity failure;
      assert iq.gw = 23 report "iq.gw again" severity failure;
      assert b = 1009 and iq.next_b = 1005 report "bv again" severity failure;
      report "PASS";
      wait;
    end if;
    pass := pass + 1;
    wait for 1 ns;
  end process;
end architecture;


-- ==== vhdl_local_package_protected_shared_20261128 ====
-- IEEE 1076-2019 4.7, 4.8, 5.6.2, 5.6.3: a package declared in an
-- architecture declares a protected type whose body is in the package body
-- declared after it in the same architecture; a shared variable of that
-- type (6.4.2.4) is declared in the architecture. Each method call
-- (4.2.2.2) runs the body of the protected type, so two calls of inc make
-- get return 2. Vivado xsim 2025.2.1 does not
-- simulate a package declared in an architecture body (XSIM 43-4187); the
-- values are those the LRM rules above give, and the same declarations in
-- a library package give 2 on xsim.
entity vhdl_local_package_protected_shared_20261128 is
end entity;

architecture sim of vhdl_local_package_protected_shared_20261128 is
  package lp is
    type pt is protected
      procedure inc;
      impure function get return integer;
    end protected;
  end package;
  package body lp is
    type pt is protected body
      variable c : integer := 0;
      procedure inc is
      begin
        c := c + 1;
      end procedure;
      impure function get return integer is
      begin
        return c;
      end function;
    end protected body;
  end package body;
  shared variable sv : lp.pt;
begin
  process
  begin
    sv.inc;
    sv.inc;
    assert sv.get = 2 report "FAIL: sv.get" severity failure;
    report "sv=" & integer'image(sv.get);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_local_package_variables ====
-- IEEE 1076-2008 4.7: a package declared in a process statement or a
-- subprogram body may declare (non-shared) variables; they are variables of
-- that process or subprogram. 4.8: a package body that is a declarative
-- item may declare variables too. Each package is elaborated in its place in
-- the declarative part, its body in its own place, and each object
-- declaration in declaration order (14.4.2.1, 14.4.2.5); a subprogram's
-- declarative part is elaborated each time it is called (14.6), so each
-- activation, recursive ones included, has its own package variables, while
-- a process's variables keep their values across its activations (11.3).
-- Their names are visible by selection and through a use clause (12.3,
-- 12.4). The expected values are derived from these clauses; Vivado xsim
-- 2025.2 does not simulate local packages ("not supported yet for
-- simulation"), so they are not verified on a commercial simulator.
entity vhdl_local_package_variables is
end entity;

architecture a of vhdl_local_package_variables is
  -- A fresh package variable on each call (14.6).
  function accumulate (n : integer) return integer is
    package cpkg is
      variable acc : integer := 100;
    end package;
    use cpkg.all;
  begin
    cpkg.acc := cpkg.acc + n;
    acc := acc + 1;
    return cpkg.acc;
  end function;

  -- Each recursive activation has its own rpkg.mine: the inner calls do
  -- not change the value this activation stored before them.
  function depth_sum (n : integer) return integer is
    package rpkg is
      variable mine : integer := -1;
    end package;
    variable inner : integer;
  begin
    rpkg.mine := n;
    if n > 0 then
      inner := depth_sum(n - 1);
    else
      inner := 0;
    end if;
    return rpkg.mine + inner;
  end function;

  -- A package body variable of a function, initialized from the formal on
  -- each call and updated by a function of the package body.
  impure function body_state (n : integer) return integer is
    package spkg is
      impure function take return integer;
    end package;
    package body spkg is
      variable s : integer := n;
      impure function take return integer is
      begin
        s := s + 1;
        return s;
      end function;
    end package body;
    variable first : integer;
  begin
    first := spkg.take;
    return first + spkg.take;
  end function;

  -- A procedure's package variable, initialized on each call.
  procedure bump_twice (x : inout integer) is
    package qpkg is
      variable step : integer := 3;
    end package;
  begin
    x := x + qpkg.step;
    qpkg.step := qpkg.step * 2;
    x := x + qpkg.step;
  end procedure;
begin
  process
    package init_pkg is
      function seed (x : integer) return integer;
    end package;
    package body init_pkg is
      function seed (x : integer) return integer is
      begin
        return 10 * x;
      end function;
    end package body;
    package ppkg is
      -- The initial value calls a function of a package elaborated earlier.
      variable count : integer := init_pkg.seed(4);
      impure function next_hidden return integer;
    end package;
    package body ppkg is
      -- Elaborated after the package declaration: count is 40 here.
      variable hidden : integer := count + 2;
      impure function next_hidden return integer is
      begin
        hidden := hidden + 1;
        return hidden;
      end function;
    end package body;
    use ppkg.all;
    -- Elaborated after ppkg: reads count's initial value.
    variable later : integer := count + 1;
    variable v : integer := 0;
  begin
    assert ppkg.count = 40 report "ppkg.count /= 40" severity failure;
    assert later = 41 report "later /= 41" severity failure;
    ppkg.count := ppkg.count + 1;
    count := count + 1;
    assert ppkg.count = 42 report "ppkg.count /= 42" severity failure;
    assert count = 42 report "count /= 42" severity failure;
    assert ppkg.next_hidden = 43 report "next_hidden /= 43" severity failure;
    assert ppkg.next_hidden = 44 report "next_hidden /= 44" severity failure;
    -- The process's package variable keeps its value across activations.
    for i in 1 to 3 loop
      ppkg.count := ppkg.count + 10;
      wait for 1 ns;
    end loop;
    assert count = 72 report "count /= 72" severity failure;
    assert accumulate(2) = 103 report "accumulate(2) /= 103" severity failure;
    assert accumulate(5) = 106 report "accumulate(5) /= 106" severity failure;
    assert depth_sum(4) = 10 report "depth_sum(4) /= 10" severity failure;
    assert body_state(1) = 5 report "body_state(1) /= 5" severity failure;
    assert body_state(10) = 23 report "body_state(10) /= 23" severity failure;
    bump_twice(v);
    assert v = 9 report "bump_twice: v /= 9" severity failure;
    bump_twice(v);
    assert v = 18 report "bump_twice: v /= 18" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_local_string_result_fallback_controls ====
-- Valid cases that must use ordinary lowering when the bounded proof declines.
entity vhdl_local_string_result_fallback_controls is
end entity;

architecture sim of vhdl_local_string_result_fallback_controls is
  type marker_t is (marker_a, marker_b);

  function "+" (left_value : marker_t; right_value : marker_t)
      return marker_t is
  begin
    if left_value = marker_a then
      return right_value;
    end if;
    return left_value;
  end function;

  function join_local(left_value : string; right_value : string)
      return string is
    variable result : string(1 to left_value'length + right_value'length);
    variable destination_index : integer := result'left;
  begin
    for index in left_value'range loop
      result(destination_index) := left_value(index);
      destination_index := destination_index + 1;
    end loop;
    for index in right_value'range loop
      result(destination_index) := right_value(index);
      destination_index := destination_index + 1;
    end loop;
    return result;
  end function;

  function early_or_local(choose_early : boolean; value : string)
      return string is
    variable result : string(1 to value'length);
    variable destination_index : integer := result'left;
  begin
    if choose_early then
      return "EARLY";
    end if;
    for index in value'range loop
      result(destination_index) := value(index);
      destination_index := destination_index + 1;
    end loop;
    return result;
  end function;
begin
  check : process
    variable joined : string(1 to 2);
    variable selected : string(1 to 5);
    variable copied : string(1 to 1);
  begin
    joined := join_local("A", "B");
    assert joined = "AB"
      report "overloaded unrelated + broke ordinary STRING lowering"
      severity failure;
    selected := early_or_local(true, "Q");
    assert selected = "EARLY"
      report "valid early STRING return was not preserved"
      severity failure;
    copied := early_or_local(false, "Q");
    assert copied = "Q"
      report "final local STRING return was not preserved"
      severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_local_string_result_shape_controls ====
-- Local-result STRING shape controls for nested, null, and constrained actuals.
entity vhdl_local_string_result_shape_controls is
end entity;

architecture sim of vhdl_local_string_result_shape_controls is
  function join(left_value : string; right_value : string) return string is
    variable result : string(1 to left_value'length + right_value'length);
    variable destination_index : integer := result'left;
  begin
    for index in left_value'range loop
      result(destination_index) := left_value(index);
      destination_index := destination_index + 1;
    end loop;
    for index in right_value'range loop
      result(destination_index) := right_value(index);
      destination_index := destination_index + 1;
    end loop;
    return result;
  end function;

  function join_descending(left_value : string; right_value : string)
      return string is
    variable result : string(left_value'length + right_value'length downto 1);
    variable destination_index : integer := result'left;
  begin
    for index in left_value'range loop
      result(destination_index) := left_value(index);
      destination_index := destination_index - 1;
    end loop;
    for index in right_value'range loop
      result(destination_index) := right_value(index);
      destination_index := destination_index - 1;
    end loop;
    return result;
  end function;
begin
  check : process
    constant descending_text : string(7 downto 6) := "AB";
    constant ascending_text : string(3 to 4) := "CD";
    variable nested_text : string(1 to 5);
    variable empty_text : string(1 to 0);
    variable descending_result : string(3 downto 1);
    variable static_result : string(1 to 4);
  begin
    nested_text := join(join("A", "BC"), join("D", "E"));
    assert nested_text = "ABCDE"
      report "nested local-result STRING calls lost their result bounds"
      severity failure;
    empty_text := join("", "");
    assert empty_text'length = 0
        and join("", "X") = "X"
        and join("X", "") = "X"
      report "null STRING actuals did not preserve local result lengths"
      severity failure;
    descending_result := join_descending("A", "BC");
    assert descending_result = "ABC"
        and descending_result'left = 3
        and descending_result'right = 1
        and not descending_result'ascending
      report "descending local-result STRING bounds were not retained"
      severity failure;
    static_result := join(descending_text, ascending_text);
    assert static_result = "ABCD"
        and static_result'left = 1
        and static_result'right = 4
      report "constrained STRING actual ranges changed concatenated content"
      severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_logic_conditions_everywhere ====
-- The condition operator is applied implicitly to a condition of type STD_ULOGIC, which is TRUE for
-- '1' and 'H' only (IEEE 1076-2008 9.2.9, 16.7): of a conditional assignment in a function that
-- elaboration calls, of a while loop, and of a wait statement; an unknown result of a matching
-- relational operator is FALSE.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_logic_conditions_everywhere is
end entity;

architecture test of bf_vhdl_logic_conditions_everywhere is
  function pick(x : std_ulogic; a, b : integer) return integer is
    variable r : integer;
  begin
    r := a when x else b;
    return r;
  end function;
  function word(x : std_ulogic) return string is
    variable r : string(1 to 3);
  begin
    r := "yes" when x else "no ";
    return r;
  end function;
  constant c0 : std_ulogic := '0';
  constant folded : integer := pick('0', 10, 20);
  signal sized : bit_vector(1 to pick('0', 3, 5));
  signal sized_high : bit_vector(1 to pick('H', 3, 5));
  signal su : std_ulogic := 'U';
begin
  su <= 'X' after 1 ns, 'L' after 2 ns, '1' after 3 ns;

  process
    variable sv : std_logic_vector(0 to 3) := "11X1";
    variable x : std_ulogic := 'X';
    variable n, k : integer := 0;
  begin
    assert folded = 20 report "a folded call" severity failure;
    assert sized'length = 5 and sized_high'length = 3 report "a folded bound" severity failure;
    assert pick('U', 1, 2) = 2 and pick('X', 1, 2) = 2 and pick('0', 1, 2) = 2
       and pick('1', 1, 2) = 1 and pick('Z', 1, 2) = 2 and pick('W', 1, 2) = 2
       and pick('L', 1, 2) = 2 and pick('H', 1, 2) = 1 and pick('-', 1, 2) = 2
      report "a literal actual" severity failure;
    assert pick(c0, 1, 2) = 2 and pick(std_ulogic'('0'), 1, 2) = 2 report "a constant" severity failure;
    assert pick(x, 1, 2) = 2 and pick(sv(0), 1, 2) = 1 report "a variable" severity failure;
    assert word('0') = "no " and word('H') = "yes" report "a string result" severity failure;
    n := 1 when sv(3) ?> sv(2) else 2;
    assert n = 2 report "?> of an X" severity failure;
    n := 1 when x ?= x else 2;
    assert n = 2 report "?= of an X" severity failure;
    n := 1 when sv(0) ?= sv(1) else 2;
    assert n = 1 report "?= of two ones" severity failure;
    while sv(k) loop
      k := k + 1;
    end loop;
    assert k = 2 report "a loop ends at X" severity failure;
    wait until su;
    assert now = 3 ns report "a wait ends at '1' only" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_logic_conversion_runtime_length ====
-- IEEE 1076-2008 16.7: STD_LOGIC_1164's TO_BITVECTOR, TO_STDULOGICVECTOR,
-- TO_STDLOGICVECTOR, TO_X01, TO_X01Z and TO_UX01 of a vector whose length
-- is known only when the call runs. The result has the argument's length,
-- indexed LENGTH-1 downto 0 (TO_X01, TO_X01Z, TO_UX01: 1 to LENGTH, the
-- package body's RESULT), and each element is the body's conversion of
-- the argument's element at the same position. The arguments are variables
-- whose bounds come from a formal, and the result of a function whose
-- length comes from a signal, so no tool folds them. Confirmed on Vivado
-- xsim 2025.2.1; nvc 1.23.1 agrees except for TO_X01's result range (it
-- gives LENGTH-1 downto 0, not the 2008 body's 1 to LENGTH).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_logic_conversion_runtime_length is
end entity;

architecture t of bf_vhdl_logic_conversion_runtime_length is
  signal n : natural := 0;
  function pattern(x : natural) return std_logic_vector is
    variable r : std_logic_vector(1 to x) := (others => 'H');
  begin
    if x > 1 then
      r(2) := 'Z';
    end if;
    return r;
  end function;
  procedure check(constant bits : in natural) is
    variable v : std_logic_vector(bits - 1 downto 0) := (others => 'L');
    variable a : std_ulogic_vector(0 to bits - 1);
    variable b : bit_vector(1 to bits);
    variable u : std_ulogic_vector(bits downto 1);
  begin
    if bits >= 4 then
      v(3 downto 0) := "1HUZ";
    end if;
    b := to_bitvector(v);
    a := to_stdulogicvector(b);
    if bits = 4 then
      assert b(1 to 4) = "1100" report "FAIL to_bitvector " & to_string(b) severity failure;
      assert a(0 to 3) = "1100" report "FAIL to_stdulogicvector " & to_string(a) severity failure;
      b := to_bitvector(v, '1');
      assert b(1 to 4) = "1111" report "FAIL xmap " & to_string(b) severity failure;
      u := to_x01(v);
      assert u(4 downto 1) = "11XX" report "FAIL to_x01 " & to_string(u) severity failure;
      u := to_x01z(v);
      assert u(4 downto 1) = "11XZ" report "FAIL to_x01z " & to_string(u) severity failure;
      u := to_ux01(v);
      assert u(4 downto 1) = "11UX" report "FAIL to_ux01 " & to_string(u) severity failure;
    end if;
    u := to_stdulogicvector(to_bitvector(v));
    assert to_bitvector(v)'left = bits - 1 and to_bitvector(v)'right = 0
      report "FAIL to_bitvector range" severity failure;
    assert to_x01(v)'left = 1 and to_x01(v)'right = bits
      report "FAIL to_x01 range" severity failure;
    assert to_stdlogicvector(b)'length = bits and to_stdulogicvector(b)'length = bits
      report "FAIL lengths" severity failure;
  end procedure;
begin
  process
    variable b : bit_vector(0 to 3);
    variable x : std_ulogic_vector(1 to 4);
  begin
    n <= 4;
    wait for 1 ns;
    check(4);
    check(6);
    check(0);
    b := to_bitvector(pattern(n));
    assert b = "1011" report "FAIL call to_bitvector " & to_string(b) severity failure;
    x := to_x01z(pattern(n));
    assert x = "1Z11" report "FAIL call to_x01z " & to_string(x) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_logical_chain_runtime_slices ====
-- A chain of logical operators over slices whose bounds only run time gives
-- (9.2.2, 8.5): each operand is lowered once (elaboration time grows with
-- the chain's length, not exponentially in it).
entity bf_vhdl_logical_chain_runtime_slices is end;
architecture sim of bf_vhdl_logical_chain_runtime_slices is
  signal b : bit_vector(1 to 64) := "1011010011101011101101001110101110110100111010111011010011101011";
  signal k : integer := 1; signal m : integer := 8;
begin
  process
    variable r : bit_vector(1 to 8);
  begin
    wait for 1 ns;
    r := b(k + 0 to m + 0) and b(k + 1 to m + 1) and b(k + 2 to m + 2) and b(k + 3 to m + 3) and b(k + 4 to m + 4) and b(k + 5 to m + 5) and b(k + 6 to m + 6) and b(k + 7 to m + 7) and b(k + 8 to m + 8) and b(k + 9 to m + 9) and b(k + 10 to m + 10) and b(k + 11 to m + 11) and b(k + 12 to m + 12) and b(k + 13 to m + 13) and b(k + 14 to m + 14) and b(k + 15 to m + 15) and b(k + 16 to m + 16) and b(k + 17 to m + 17) and b(k + 18 to m + 18) and b(k + 19 to m + 19) and b(k + 20 to m + 20) and b(k + 21 to m + 21) and b(k + 22 to m + 22) and b(k + 23 to m + 23) and b(k + 24 to m + 24) and b(k + 25 to m + 25) and b(k + 26 to m + 26) and b(k + 27 to m + 27) and b(k + 28 to m + 28) and b(k + 29 to m + 29) and b(k + 30 to m + 30) and b(k + 31 to m + 31) and b(k + 32 to m + 32) and b(k + 33 to m + 33) and b(k + 34 to m + 34) and b(k + 35 to m + 35) and b(k + 36 to m + 36) and b(k + 37 to m + 37) and b(k + 38 to m + 38) and b(k + 39 to m + 39);
    assert r = "00000000" report "and chain" severity failure;
    r := b(k + 0 to m + 0) xor b(k + 1 to m + 1) xor b(k + 2 to m + 2) xor b(k + 3 to m + 3) xor b(k + 4 to m + 4) xor b(k + 5 to m + 5) xor b(k + 6 to m + 6) xor b(k + 7 to m + 7) xor b(k + 8 to m + 8) xor b(k + 9 to m + 9) xor b(k + 10 to m + 10) xor b(k + 11 to m + 11) xor b(k + 12 to m + 12) xor b(k + 13 to m + 13) xor b(k + 14 to m + 14) xor b(k + 15 to m + 15) xor b(k + 16 to m + 16) xor b(k + 17 to m + 17) xor b(k + 18 to m + 18) xor b(k + 19 to m + 19) xor b(k + 20 to m + 20) xor b(k + 21 to m + 21) xor b(k + 22 to m + 22) xor b(k + 23 to m + 23) xor b(k + 24 to m + 24) xor b(k + 25 to m + 25) xor b(k + 26 to m + 26) xor b(k + 27 to m + 27) xor b(k + 28 to m + 28) xor b(k + 29 to m + 29) xor b(k + 30 to m + 30) xor b(k + 31 to m + 31) xor b(k + 32 to m + 32) xor b(k + 33 to m + 33) xor b(k + 34 to m + 34) xor b(k + 35 to m + 35) xor b(k + 36 to m + 36) xor b(k + 37 to m + 37) xor b(k + 38 to m + 38) xor b(k + 39 to m + 39);
    assert r = "00110101" report "xor chain" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_logical_operations_of_runtime_range_slices ====
-- Logical operations of slices by a formal's range have those slices' length
-- and elements (9.2.2, 8.5), compared with other such slices (9.2.3); an
-- integer-array constant initialized by an element concatenated with a
-- qualified aggregate has its value's index range (9.2.5).
entity bf_vhdl_logical_operations_of_runtime_range_slices is
end entity;

architecture sim of bf_vhdl_logical_operations_of_runtime_range_slices is
  type T is array (natural range <>) of integer;
  subtype EL is integer;
  constant b8 : bit_vector(1 to 8) := "10110100";
  constant ku : T := EL'(55) & T'((1, 2, 3, 4, 5, 6, 7, 8));
  constant kl : T := 55 & T'((1, 2, 3, 4));
  constant cn : T(3 to 2) := (others => 55);
begin
  process
    variable w8 : bit_vector(1 to 8) := "01110010";
    variable w24 : bit_vector(2 to 4);
    variable v24 : T(2 to 4);
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(g : bit_vector; y : bit_vector; x : T) is
    begin
      check((b8(y'range) and g(y'range)) = "011", "and value");
      check((b8(y'range) and g(y'range)) = (b8(y'range) and g(y'range)), "and = and");
      check((b8(y'range) or g(y'range)) /= b8(y'range), "or /= slice");
      check((not b8(y'range)) = "100", "not value");
      check((b8(y'range) xor g(y'range)) = "100", "xor value");
      check(ku'length = 9 and ku'left = 0, "ku bounds");
      check(kl'length = 5 and kl'right = 4, "kl bounds");
      check(ku(x'range) /= cn, "int slice /= null");
      check(not (cn = ku(x'range)), "null = int slice");
      check(ku(x'range) = (2, 3, 4), "int slice value");
    end procedure;
  begin
    u(w8, w24, v24);
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;


-- ==== e7_logical_scalar_constant_bounds ====
-- IEEE 1076-2019 9.2.2, 5.2.2.1, 16.2.3, 9.4: the predefined logical
-- operators of BOOLEAN and BIT yield FALSE/'0' or TRUE/'1', whose positions
-- are 0 and 1; a constant computed with them is static, so a range bound,
-- an array length and a generate condition take its value (xnor of two
-- equal values is TRUE, position 1). Values verified on Vivado xsim
-- 2025.2.1.
entity e7_logical_scalar_constant_bounds is
end entity;

architecture test of e7_logical_scalar_constant_bounds is
    constant xnor_tt : integer := boolean'pos(true xnor true);
    constant xnor_tf : integer := boolean'pos(true xnor false);
    constant xor_tt : integer := boolean'pos(true xor true);
    constant nand_tt : integer := boolean'pos(true nand true);
    constant nor_ff : integer := boolean'pos(false nor false);
    constant and_tf : integer := boolean'pos(true and false);
    constant or_tf : integer := boolean'pos(true or false);
    constant not_f : integer := boolean'pos(not false);
    constant bxnor_00 : integer := bit'pos('0' xnor '0');
    constant bxnor_10 : integer := bit'pos('1' xnor '0');
    constant bnand_11 : integer := bit'pos('1' nand '1');
    signal v_xnor : bit_vector(1 to boolean'pos(true xnor true) + 1);
    signal v_bxnor : bit_vector(1 to bit'pos('0' xnor '0') + 1);
    signal v_nor : bit_vector(1 to boolean'pos(false nor false) + 1);
    signal generated : boolean := false;
begin
    g : if boolean'pos(true xnor true) = 1 generate
        generated <= true;
    end generate;

    process
    begin
        wait for 1 ns;
        report "xnor_tt=" & integer'image(xnor_tt) & " xnor_tf=" & integer'image(xnor_tf)
            & " xor_tt=" & integer'image(xor_tt) & " nand_tt=" & integer'image(nand_tt)
            & " nor_ff=" & integer'image(nor_ff) & " and_tf=" & integer'image(and_tf)
            & " or_tf=" & integer'image(or_tf) & " not_f=" & integer'image(not_f);
        report "bxnor_00=" & integer'image(bxnor_00) & " bxnor_10=" & integer'image(bxnor_10)
            & " bnand_11=" & integer'image(bnand_11)
            & " len_xnor=" & integer'image(v_xnor'length)
            & " len_bxnor=" & integer'image(v_bxnor'length)
            & " len_nor=" & integer'image(v_nor'length)
            & " generated=" & boolean'image(generated);
        assert xnor_tt = 1 and xnor_tf = 0 and xor_tt = 0 and nand_tt = 0
            and nor_ff = 1 and and_tf = 0 and or_tf = 1 and not_f = 1
            report "boolean logical constant" severity failure;
        assert bxnor_00 = 1 and bxnor_10 = 0 and bnand_11 = 0
            report "bit logical constant" severity failure;
        assert v_xnor'length = 2 and v_bxnor'length = 2 and v_nor'length = 2
            report "logical bound" severity failure;
        assert generated report "logical generate condition" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_logical_array_rank_controls_batch59 ====
entity logical_array_rank_controls is
end entity;

architecture rtl of logical_array_rank_controls is
  type row_type is array (2 downto 0) of boolean;
  type matrix is array (1 to 1, 1 to 1) of boolean;

  function "and" (left, right : matrix) return matrix is
  begin
    return left;
  end function;

  function "not" (value : matrix) return matrix is
  begin
    return value;
  end function;
begin
  process
    variable left_row : row_type := (true, false, true);
    variable right_row : row_type := (false, true, true);
    variable result_row : row_type;
    variable left_matrix : matrix := (1 => (1 => true));
    variable right_matrix : matrix := (1 => (1 => false));
    variable result_matrix : matrix;
  begin
    result_row := left_row xor right_row;
    assert result_row = row_type'(true, true, false) severity failure;
    result_row := not left_row;
    assert result_row = row_type'(false, true, false) severity failure;
    result_matrix := left_matrix and right_matrix;
    assert result_matrix(1, 1) severity failure;
    result_matrix := not right_matrix;
    assert not result_matrix(1, 1) severity failure;
    assert not false severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_long_slice_inout_actual ====
-- IEEE 1076-2008 8.5, 9.3.4: an inout actual `mem(p)((k * 8) + 7 downto k * 8)`
-- of an element std_logic_vector(W - 1 downto 0), W = 1, is a slice of static
-- length 8 longer than its prefix: evaluating it always fails, which is an
-- error only when the call runs; a branch never taken elaborates and runs
-- (Xilinx simprim X_RAMB16BWE 8-bit column write under default widths, gate
-- BE R5). nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_long_slice_inout_actual is
  generic (W : integer := 1);
end entity;
architecture a of be_r5_vhdl_long_slice_inout_actual is
  type mem_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure wr(constant di : in std_logic_vector; variable mem_proc : inout std_logic_vector) is
    alias mem_proc_tmp : std_logic_vector(mem_proc'length - 1 downto 0) is mem_proc;
  begin
    mem_proc_tmp(0) := di(di'low);
  end procedure;
begin
  process
    variable mem : mem_t := (others => (others => '0'));
    variable p : integer := 2;
    variable k : integer := 0;
    variable a_width : integer := 1;
  begin
    if a_width >= W then
      wr("1", mem(p));
    else
      wr("11111111", mem(p)((k * 8) + 7 downto (k * 8)));
    end if;
    assert mem(2) = "1" report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
