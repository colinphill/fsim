-- fsim: top=k3_use_instance_type_component top=d8_user_array_named_unsigned(tb) top=e3_user_operator_fold(test) top=e5_user_ordering_record_arrays(test) top=e7_user_operator_constant_bounds(test) top=e7_user_operator_index_fold(test) top=e7_user_operator_static_fold(test) top=e7_user_real_operator_capability(test) top=e7_user_real_operator_constant(test) top=k3_user_guard_signal(t) top=k5_user_plus_generic_constant(test) top=m39_user_operator_subtype_bound(test) top=vhdl_user_attribute_decorated_entity(a) top=vhdl_user_attribute_entity_classes(a) top=vhdl_user_attribute_value_declared_type(a) top=vhdl_user_function_standard_type_name_20261126(sim) top=vhdl_user_integer_physical_signed_20261126(test) top=vhdl_user_resolved_port_driver_initial_20261127(sim) top=bf_uvvm_access_double_dereference_shaped(t) top=bf_uvvm_access_element_inout_actual(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== k3_use_instance_type_component ====
-- IEEE 1076-2019 4.9, 12.4, 7.3.3: the subtypes a package instance declares
-- are made visible to an entity and to an architecture by use clauses
-- (`L.P.all` and `L.P.X`); a component declaration names them in its ports,
-- and the default binding pairs the component with the entity whose ports
-- have the same types.
package k3_uitc_generic_pkg is
  generic (WIDTH : positive);
  subtype word_t is bit_vector(WIDTH - 1 downto 0);
  subtype count_t is integer range 0 to WIDTH;
end package;

package k3_uitc_pkg is new work.k3_uitc_generic_pkg generic map (WIDTH => 4);

use work.k3_uitc_pkg.all;
entity k3_uitc_leaf is
  port (word_in : in word_t; count_out : out count_t);
end entity;

architecture rtl of k3_uitc_leaf is
begin
  process (word_in)
    variable ones : count_t;
  begin
    ones := 0;
    for i in word_in'range loop
      if word_in(i) = '1' then
        ones := ones + 1;
      end if;
    end loop;
    count_out <= ones;
  end process;
end architecture;

use work.k3_uitc_pkg.word_t;
use work.k3_uitc_pkg.count_t;
entity k3_use_instance_type_component is
end entity;

architecture sim of k3_use_instance_type_component is
  component k3_uitc_leaf is
    port (word_in : in word_t; count_out : out count_t);
  end component;
  signal word : word_t := "1011";
  signal count : count_t;
begin
  u : component k3_uitc_leaf
    port map (word_in => word, count_out => count);

  check : process
  begin
    wait for 1 ns;
    assert word'length = 4
      report "FAIL: package instance word_t has the wrong length"
      severity failure;
    assert count = 3
      report "FAIL: the component bound to the wrong entity: "
        & integer'image(count)
      severity failure;
    word <= "1111";
    wait for 1 ns;
    assert count = count_t'high
      report "FAIL: count_t'high is not the instance's WIDTH"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_user_array_named_unsigned ====
-- IEEE 1076-2019 12.3, 9.3.6: a design's own array type named UNSIGNED (no
-- library is used) is that type, closely related to BIT_VECTOR through its
-- BIT elements.
entity d8_user_array_named_unsigned is
end entity;

architecture tb of d8_user_array_named_unsigned is
    type unsigned is array (integer range <>) of bit;
    signal data : unsigned(0 to 7) := x"A5";
    signal bv : bit_vector(0 to 7);
begin
    process
    begin
        bv <= bit_vector(data);
        wait for 1 ns;
        assert bv = x"A5" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e3_user_operator_fold ====
-- IEEE 1076-2008 12.5, 9.4.1: an operator whose overload resolution selects
-- an explicit function ("+" and "<" declared for COUNT in another unit) is a
-- function call, also inside a pure function called with constant actuals;
-- it is never folded as the predefined operation of COUNT's base type.
package e3_counts is
    type count is range 0 to 100;
    function "+" (l, r : count) return count;
    function "<" (l, r : count) return boolean;
end package;

package body e3_counts is
    function "+" (l, r : count) return count is
    begin
        return 7;
    end function;
    function "<" (l, r : count) return boolean is
    begin
        return true;
    end function;
end package body;

use work.e3_counts.all;

entity e3_user_operator_fold is
end entity;

architecture test of e3_user_operator_fold is
    function sum (l, r : count) return count is
    begin
        return l + r;
    end function;
    function less (l, r : count) return boolean is
    begin
        return l < r;
    end function;
begin
    process
        variable c : count;
    begin
        c := sum(1, 2);
        assert c = 7 report "sum folded as predefined +" severity failure;
        assert less(2, 1) report "less folded as predefined <" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e5_user_ordering_record_arrays ====
-- IEEE 1076-2008 9.2.3, 12.3, 12.5: no predefined ordering operator exists
-- for an array of records; user-declared "<", "<=", ">" and ">=" on such an
-- array are ordinary functions, each call selecting its own (here each
-- compares element 0's F the opposite way, so the predefined meaning would
-- give the other answer).
-- Vivado xsim 2025.2.1 accepts it and prints the same values:
--   x < y = FALSE, x <= y = FALSE, x > y = TRUE, x >= y = TRUE
entity e5_user_ordering_record_arrays is
end entity;

architecture test of e5_user_ordering_record_arrays is
  type rec is record
    f : integer;
  end record;
  type arr is array (0 to 1) of rec;
  function "<" (l, r : arr) return boolean is
  begin
    return l(0).f > r(0).f;
  end function;
  function "<=" (l, r : arr) return boolean is
  begin
    return l(0).f >= r(0).f;
  end function;
  function ">" (l, r : arr) return boolean is
  begin
    return l(0).f < r(0).f;
  end function;
  function ">=" (l, r : arr) return boolean is
  begin
    return l(0).f <= r(0).f;
  end function;
begin
  process
    variable x : arr := (others => (f => 1));
    variable y : arr := (others => (f => 2));
  begin
    report "x < y = " & boolean'image(x < y);
    report "x <= y = " & boolean'image(x <= y);
    report "x > y = " & boolean'image(x > y);
    report "x >= y = " & boolean'image(x >= y);
    assert not (x < y) and not (x <= y) and (x > y) and (x >= y)
      report "user ordering operators not selected" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e7_user_operator_constant_bounds ====
-- IEEE 1076-2019 12.3, 12.5, 9.4: "+" and "*" declared for COUNT beside its
-- type hide the implicit ones (12.3); in a constant, a range bound, an
-- array index constraint and a generic default, overload resolution
-- selects the explicit function, which is called, never folded as the
-- predefined addition or multiplication of COUNT's base type. Values
-- verified on Vivado xsim 2025.2.1.
package e7_bound_ops is
    type count is range 0 to 1000;
    function "+" (l, r : count) return count;
    function "*" (l, r : count) return count;
end package;

package body e7_bound_ops is
    function "+" (l, r : count) return count is
    begin
        return count(integer(l) + integer(r) + 10);
    end function;
    function "*" (l, r : count) return count is
    begin
        return count(integer(l) * integer(r) + 1);
    end function;
end package body;

use work.e7_bound_ops.all;

entity e7_user_operator_constant_bounds is
    generic (g : count := 1 + 2);
end entity;

architecture test of e7_user_operator_constant_bounds is
    constant c : count := 3 + 10;
    constant m : count := 2 * 3;
    type counted is array (count range 1 to m) of bit;
    signal v : bit_vector(1 to integer(count'(1) + 1));
begin
    process
        variable a : counted;
    begin
        report "c=" & integer'image(integer(c)) & " m=" & integer'image(integer(m))
            & " g=" & integer'image(integer(g)) & " len=" & integer'image(v'length)
            & " arr=" & integer'image(a'length);
        assert c = 23 report "c folded as predefined +" severity failure;
        assert m = 7 report "m folded as predefined *" severity failure;
        assert g = 13 report "generic default folded as predefined +" severity failure;
        assert v'length = 12 report "bound folded as predefined +" severity failure;
        assert a'length = 7 report "index range folded as predefined *" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e7_user_operator_index_fold ====
-- IEEE 1076-2019 12.3, 12.5, 9.2.5, 9.2.6: "+" and "-" declared with the
-- integer type MYINT (binary and unary) are homographs of its implicitly
-- declared operations and hide them (12.3), so c + 4, c - 9, -c and +k call
-- the declared (impure) functions. An index written with them selects the
-- element the functions return (1, 7, 3, 5), never the one the predefined
-- operation would give (9, -4, -3, 9: outside the index range 0 to 7), and
-- no index check before the run may fold them as the predefined operations
-- (9.4.3, 8.4). Values verified on Vivado xsim 2025.2.1.
package e7_index_fold_ops is
    type myint is range -100 to 100;
    impure function "+" (a, b : myint) return myint;
    impure function "-" (a, b : myint) return myint;
    impure function "-" (a : myint) return myint;
    impure function "+" (a : myint) return myint;
end package;

package body e7_index_fold_ops is
    impure function "+" (a, b : myint) return myint is
    begin
        return myint'val(myint'pos(a) - myint'pos(b));
    end function;
    impure function "-" (a, b : myint) return myint is
    begin
        return myint'val(myint'pos(b) - myint'pos(a) + 3);
    end function;
    impure function "-" (a : myint) return myint is
    begin
        return a;
    end function;
    impure function "+" (a : myint) return myint is
    begin
        return myint'val(myint'pos(a) - 4);
    end function;
end package body;

use work.e7_index_fold_ops.all;

entity e7_user_operator_index_fold is
end entity;

architecture test of e7_user_operator_index_fold is
    type arr is array (myint range 0 to 7) of integer;
    constant c : myint := 5;
    constant k : myint := 9;
    constant m : myint := 3;
    signal s : arr := (others => 0);
begin
    process
    begin
        s(c + 4) <= 11;
        s(c - 9) <= 22;
        s(-m) <= 33;
        s(+k) <= 44;
        wait for 1 ns;
        report "s=" & integer'image(s(1)) & " " & integer'image(s(7))
            & " " & integer'image(s(3)) & " " & integer'image(s(5));
        assert s(1) = 11 and s(7) = 22 and s(3) = 33 and s(5) = 44
            report "an index with a declared operator was folded as predefined"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e7_user_operator_static_fold ====
-- IEEE 1076-2019 12.4, 12.5, 9.3.6: "*" (REAL, REAL) and "*" (TIME, REAL)
-- declared in a used package and the predefined "*" of REAL and TIME from
-- STD.STANDARD are potentially visible homographs; the implicit ones are
-- not made directly visible (12.4), so x * y of two REAL constants and
-- 2 ns * 1.5 call the explicit functions. The constants computed with them
-- (n = INTEGER(7.0), d = 5 ns) and the array bounds written with those
-- constants take the functions' results, never the predefined
-- multiplication (12, 3 ns). Values verified on Vivado xsim 2025.2.1.
package e7_static_fold_ops is
    function "*" (l, r : real) return real;
    function "*" (l : time; r : real) return time;
end package;

package body e7_static_fold_ops is
    function "*" (l, r : real) return real is
    begin
        return l + r;
    end function;
    function "*" (l : time; r : real) return time is
    begin
        return 5 ns;
    end function;
end package body;

use work.e7_static_fold_ops.all;

entity e7_user_operator_static_fold is
end entity;

architecture test of e7_user_operator_static_fold is
    constant x : real := 3.0;
    constant y : real := 4.0;
    constant n : integer := integer(x * y);
    signal v : bit_vector(1 to n);
    constant d : time := 2 ns * 1.5;
    constant m : integer := d / 1 ns;
    signal w : bit_vector(1 to m);
begin
    process
    begin
        report "n=" & integer'image(n) & " len=" & integer'image(v'length)
            & " d=" & time'image(d) & " m=" & integer'image(m)
            & " wlen=" & integer'image(w'length);
        assert n = 7 report "x * y folded as predefined *" severity failure;
        assert v'length = 7 report "bound folded as predefined *" severity failure;
        assert d = 5 ns report "2 ns * 1.5 folded as predefined *" severity failure;
        assert m = 5 and w'length = 5 report "physical bound folded as predefined *" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e7_user_real_operator_capability ====
-- IEEE 1076-2019 12.4, 12.5, 9.4: "*" (REAL, REAL) declared in a used
-- package and the predefined "*" of REAL are potentially visible
-- homographs; the implicit one is not made directly visible (12.4), so
-- X * Y of two REAL constants calls the explicit function (here L + R)
-- wherever the expression is written: a real argument of a fixed-point
-- conversion (IEEE 1076-2019 G.3), an operand of the predefined
-- negation and addition, and the bound of a REAL subtype declared in the
-- process, which is evaluated when the declaration is elaborated (14.4.2.1,
-- 5.2.1; its 'HIGH is 7.0). The lowering never folds it as the predefined
-- multiplication (that would give 12.0). Values verified on Vivado xsim
-- 2025.2.1.
package e7_cap_real_ops is
    function "*" (l, r : real) return real;
end package;

package body e7_cap_real_ops is
    function "*" (l, r : real) return real is
    begin
        return l + r;
    end function;
end package body;

library ieee;
use ieee.fixed_pkg.all;
use work.e7_cap_real_ops.all;

entity e7_user_real_operator_capability is
end entity;

architecture test of e7_user_real_operator_capability is
begin
    process
        constant x : real := 3.0;
        constant y : real := 4.0;
        subtype bounded is real range 0.0 to x * y;
        variable q : bounded := 1.0;
        variable s : sfixed(7 downto -3);
        variable u : ufixed(7 downto -3);
    begin
        s := to_sfixed(x * y, 7, -3);
        u := to_ufixed(-(x * y) + 10.0, 7, -3);
        report "s=" & real'image(to_real(s)) & " u=" & real'image(to_real(u))
            & " high=" & real'image(bounded'high) & " q=" & real'image(q);
        assert to_real(s) = 7.0 report "fixed argument folded as predefined *" severity failure;
        assert to_real(u) = 3.0 report "negated operand folded as predefined *" severity failure;
        assert bounded'high = 7.0 report "subtype bound folded as predefined *" severity failure;
        assert bounded'low = 0.0 report "subtype low bound wrong" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e7_user_real_operator_constant ====
-- IEEE 1076-2019 12.4, 12.5, 9.4: "*" (REAL, REAL) declared in a used
-- package and the predefined "*" of REAL from STD.STANDARD are potentially
-- visible homographs; the implicit one is not made directly visible (12.4),
-- so a constant and a generic default of type REAL computed with "*" call
-- the explicit function and are never folded as the predefined
-- multiplication. The operand of a type conversion is typed without a
-- target type (9.3.6): 3.0 * 4.0 has a legal interpretation without an
-- implicit conversion of its literals, the universal_real "*", so that one
-- applies there (n = 12). Values verified on Vivado xsim 2025.2.1.
package e7_real_ops is
    function "*" (l, r : real) return real;
end package;

package body e7_real_ops is
    function "*" (l, r : real) return real is
    begin
        return l + r;
    end function;
end package body;

use work.e7_real_ops.all;

entity e7_user_real_operator_constant is
    generic (g : real := 4.0 * 5.0);
end entity;

architecture test of e7_user_real_operator_constant is
    constant r : real := 1.0 * 2.0;
    constant n : integer := integer(3.0 * 4.0);
    signal v : bit_vector(1 to n);
begin
    process
    begin
        report "r=" & real'image(r) & " g=" & real'image(g)
            & " n=" & integer'image(n) & " len=" & integer'image(v'length);
        assert r = 3.0 report "r folded as predefined *" severity failure;
        assert g = 9.0 report "generic default folded as predefined *" severity failure;
        assert n = 12 report "conversion operand not the universal *" severity failure;
        assert v'length = 12 report "bound not the universal *" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== k3_user_guard_signal ====
-- IEEE 1076-2008 11.6: the signal GUARD of a guarded assignment is a block's
-- implicit GUARD or an explicitly declared signal of type BOOLEAN visible at
-- the assignment. Here a user signal GUARD drives:
--   q1  a guarded assignment outside any block;
--   q2  a guarded assignment in a nested block without a guard condition,
--       where the outer user GUARD is visible (12.3);
-- and in a guarded block the block's implicit GUARD (11.2) hides the user
-- GUARD (12.3: an inner homograph hides the outer one), so q3 follows EN.
-- The targets are unguarded, so each equivalent process is
-- `if GUARD then <assignment> end if;` sensitive to GUARD and D (11.6 d, e).
--   1 ns: GUARD false, EN false, D = 5          -> q1 = q2 = q3 = 0
--   2 ns: GUARD rose at 1 ns                    -> q1 = q2 = 5, q3 = 0
--   3 ns: D = 6 at 2 ns, GUARD true             -> q1 = q2 = 6, q3 = 0
--   5 ns: GUARD false and EN true at 3 ns, D = 7 at 4 ns
--                                               -> q1 = q2 = 6, q3 = 7
entity k3_user_guard_signal is
end entity;

architecture t of k3_user_guard_signal is
  signal guard : boolean := false;
  signal en : boolean := false;
  signal d : integer := 0;
  signal q1, q2, q3 : integer := 0;
  signal ok : boolean := true;
begin
  q1 <= guarded d;

  plain : block
  begin
    q2 <= guarded d;
  end block;

  guarded_block : block (en)
  begin
    q3 <= guarded d;
  end block;

  process
    procedure check (constant at_ns : in integer;
                     constant e1, e2, e3 : in integer) is
    begin
      if q1 /= e1 or q2 /= e2 or q3 /= e3 then
        report "at " & integer'image(at_ns) & " ns: q1=" & integer'image(q1)
          & " q2=" & integer'image(q2) & " q3=" & integer'image(q3)
          severity failure;
        ok <= false;
      end if;
    end procedure;
  begin
    d <= 5;
    wait for 1 ns;
    check(1, 0, 0, 0);
    guard <= true;
    wait for 1 ns;
    check(2, 5, 5, 0);
    d <= 6;
    wait for 1 ns;
    check(3, 6, 6, 0);
    guard <= false;
    en <= true;
    wait for 1 ns;
    d <= 7;
    wait for 1 ns;
    check(5, 6, 6, 7);
    wait for 0 ns;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== k5_user_plus_generic_constant ====
-- IEEE 1076-2008 12.5, 9.2.1, 9.4.3, 14.3: an operator is a call of the
-- function overload resolution selects. Two user "+" overloads of COUNT,
-- (COUNT, COUNT) and (COUNT, INTEGER), the first one hiding COUNT's
-- predefined "+" (12.3), appear in constants and in a port subtype that
-- depend on the generics of an entity instantiated twice. Each occurrence
-- applies the overload its operand types select, with each instance's
-- actuals (a globally static call, 9.4.3), never the predefined "+" and
-- never the other overload. Expected values derived from the LRM, not yet
-- confirmed on another simulator:
--   "+"(l, r : COUNT)            = l + r + 100
--   "+"(l : COUNT; r : INTEGER)  = 10 * l + r
--   N = 3, M = 4:  N + N = 106, N + M = 34
--   N = 5, M = 1:  N + N = 110, N + M = 51
package k5_plus_pkg is
    type count is range 0 to 1000;
    function "+" (l, r : count) return count;
    function "+" (l : count; r : integer) return count;
end package;

package body k5_plus_pkg is
    function "+" (l, r : count) return count is
        variable a : integer := count'pos(l);
        variable b : integer := count'pos(r);
    begin
        return count'val(a + b + 100);
    end function;

    function "+" (l : count; r : integer) return count is
        variable a : integer := count'pos(l);
    begin
        return count'val(a * 10 + r);
    end function;
end package body;

use work.k5_plus_pkg.all;

entity k5_plus_child is
    generic (n : count; m : integer; exp_nn : integer; exp_nm : integer);
    port (o : out bit_vector(integer(n + n) - 1 downto 0));
end entity;

architecture a of k5_plus_child is
    constant c_nn : count := n + n;
    constant c_nm : count := n + m;
    signal v : bit_vector(0 to integer(c_nm) - 1);
begin
    o <= (others => '1');
    v <= (others => '0');

    process
    begin
        assert integer(c_nn) = exp_nn
            report "N + N did not apply ""+""(COUNT, COUNT)" severity failure;
        assert integer(c_nm) = exp_nm
            report "N + M did not apply ""+""(COUNT, INTEGER)" severity failure;
        assert o'length = exp_nn
            report "port width N + N did not apply ""+""(COUNT, COUNT)"
            severity failure;
        assert v'length = exp_nm
            report "signal width N + M did not apply ""+""(COUNT, INTEGER)"
            severity failure;
        wait;
    end process;
end architecture;

entity k5_user_plus_generic_constant is
end entity;

architecture test of k5_user_plus_generic_constant is
    signal s1 : bit_vector(105 downto 0);
    signal s2 : bit_vector(109 downto 0);
begin
    u1 : entity work.k5_plus_child
        generic map (n => 3, m => 4, exp_nn => 106, exp_nm => 34)
        port map (o => s1);
    u2 : entity work.k5_plus_child
        generic map (n => 5, m => 1, exp_nn => 110, exp_nm => 51)
        port map (o => s2);

    process
    begin
        wait for 1 ns;
        assert s1 = (s1'range => '1') report "u1 port value" severity failure;
        assert s2 = (s2'range => '1') report "u2 port value" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== m39_user_operator_subtype_bound ====
-- IEEE 1076-2019 12.5, 9.2.1, 9.3.6, 5.2.3: in `subtype b1 is count range 0
-- to c * 2` the "*" (count, count) declared in the used package is the only
-- "*" of COUNT operands, so the bound is the value of that function call:
-- 23 * 2 + 1 = 47. The function body converts between the integer types
-- COUNT and INTEGER (closely related, 9.3.6), so evaluating the bound runs
-- those conversions and the qualified expression COUNT'(...) (9.3.5).
-- b2 uses a named function, twice(23) = 23 * 2 + 3 = 49. A signal sized by
-- b1'high has 48 elements. Values verified on Vivado xsim 2025.2.1.
package m39_count_ops is
    type count is range 0 to 1000;
    function "*" (l, r : count) return count;
    function twice (l : count) return count;
end package;

package body m39_count_ops is
    function "*" (l, r : count) return count is
        variable t : integer;
    begin
        t := integer(l) * integer(r);
        return count'(count(t + 1));
    end function;
    function twice (l : count) return count is
    begin
        return count(integer(l) * 2 + 3);
    end function;
end package body;

use work.m39_count_ops.all;

entity m39_user_operator_subtype_bound is
end entity;

architecture test of m39_user_operator_subtype_bound is
    constant c : count := 23;
    subtype b1 is count range 0 to c * 2;
    subtype b2 is count range 0 to twice(c);
    constant k : count := c * 2;
    signal v : bit_vector(0 to integer(b1'high)) := (others => '0');
begin
    process
        variable x : b1 := 5;
    begin
        report "b1'high=" & count'image(b1'high) & " b2'high=" & count'image(b2'high)
            & " k=" & count'image(k) & " v'length=" & integer'image(v'length)
            & " x=" & count'image(x);
        assert b1'high = 47 report "b1'high is not the user * value" severity failure;
        assert b2'high = 49 report "b2'high is not twice(c)" severity failure;
        assert integer(b1'high) = 47 report "integer(b1'high)" severity failure;
        assert k = 47 report "k is not the user * value" severity failure;
        assert v'length = 48 report "v'length" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_user_attribute_decorated_entity ====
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


-- ==== vhdl_user_attribute_entity_classes ====
-- IEEE 1076-2019 7.2, 8.6: user-defined attribute values of named entities
-- of each entity class (entity, architecture, package, label, signal,
-- variable, constant, type, subtype, function, procedure, component,
-- literal, units, group, file), through `others` and `all`, and for
-- specifications written in a package and read through visibility (12.4).
-- Expected values from the LRM; not verified on a commercial simulator.
package vuaec_pkg is
  attribute tag : integer;
  attribute mark : boolean;
  type t is (red, green, blue);
  attribute tag of red : literal is 11;
  attribute tag of green [return t] : literal is 12;
  type dist is range 0 to 1000
    units
      mm;
      cm = 10 mm;
    end units;
  attribute tag of cm : units is 13;
  subtype st is integer range 0 to 9;
  attribute tag of t : type is 14;
  attribute tag of st : subtype is 15;
  constant c : integer := 3;
  constant c2 : integer := 4;
  attribute tag of c : constant is 16;
  attribute tag of others : constant is 18;
  function fn return integer;
  attribute tag of fn : function is 27;
  procedure p (x : integer);
  attribute tag of p : procedure is 17;
  attribute tag of vuaec_pkg : package is 19;
end package;

package body vuaec_pkg is
  function fn return integer is
  begin
    return 0;
  end function;
  procedure p (x : integer) is
  begin
  end procedure;
end package body;

use work.vuaec_pkg;
use work.vuaec_pkg.all;
entity vhdl_user_attribute_entity_classes is
  attribute tag of vhdl_user_attribute_entity_classes : entity is 22;
end entity;

architecture a of vhdl_user_attribute_entity_classes is
  signal s1, s2 : bit;
  attribute mark of all : signal is true;
  group pair is (signal, signal);
  group g : pair (s1, s2);
  attribute tag of g : group is 20;
  type ft is file of integer;
  file fh : ft;
  attribute tag of fh : file is 21;
  attribute tag of a : architecture is 23;
  component comp
  end component;
  attribute tag of comp : component is 24;
  attribute tag of check : label is 25;
begin
  check : process
    variable v : integer;
    attribute tag of v : variable is 26;
  begin
    assert red'tag = 11 report "red'tag /= 11" severity failure;
    assert green'tag = 12 report "green'tag /= 12" severity failure;
    assert cm'tag = 13 report "cm'tag /= 13" severity failure;
    assert t'tag = 14 report "t'tag /= 14" severity failure;
    assert st'tag = 15 report "st'tag /= 15" severity failure;
    assert c'tag = 16 report "c'tag /= 16" severity failure;
    assert c2'tag = 18 report "c2'tag /= 18" severity failure;
    assert fn'tag = 27 report "fn'tag /= 27" severity failure;
    assert p'tag = 17 report "p'tag /= 17" severity failure;
    assert vuaec_pkg'tag = 19 report "vuaec_pkg'tag /= 19" severity failure;
    assert g'tag = 20 report "g'tag /= 20" severity failure;
    assert fh'tag = 21 report "fh'tag /= 21" severity failure;
    assert vhdl_user_attribute_entity_classes'tag = 22
      report "entity'tag /= 22" severity failure;
    assert a'tag = 23 report "a'tag /= 23" severity failure;
    assert comp'tag = 24 report "comp'tag /= 24" severity failure;
    assert check'tag = 25 report "check'tag /= 25" severity failure;
    assert v'tag = 26 report "v'tag /= 26" severity failure;
    assert s1'mark and s2'mark report "s1'mark, s2'mark /= true" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_user_attribute_value_declared_type ====
-- IEEE 1076-2019 6.7, 7.2, 8.6: the value of a user-defined attribute name
-- has the type of the attribute declaration, as the declaration's type mark
-- denotes where it is written. Neither the type COLOR nor its literals are
-- visible where `vuavdt_pkg'r` is used (only `use work.vuavdt_pkg;`, 12.4);
-- the value is still of type COLOR and equals `vuavdt_pkg.green`. The
-- implicit "=" of COLOR is not directly visible either (12.4), so it is
-- named by selection (8.3). Expected values from the LRM; not verified on a
-- commercial simulator.
package vuavdt_pkg is
  type color is (red, green, blue);
  attribute r : color;
  attribute r of vuavdt_pkg : package is green;
end package;

use work.vuavdt_pkg;
entity vhdl_user_attribute_value_declared_type is
end entity;

architecture a of vhdl_user_attribute_value_declared_type is
begin
  check : process
  begin
    assert vuavdt_pkg."="(vuavdt_pkg'r, vuavdt_pkg.green)
      report "r /= green" severity failure;
    assert vuavdt_pkg.color'pos(vuavdt_pkg'r) = 1 report "pos /= 1" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_user_function_standard_type_name_20261126 ====
-- IEEE 1076-2008 12.3, 12.4: a function declared in an architecture with
-- the designator of a STD.STANDARD type (NATURAL, BIT) hides that type
-- inside the architecture (the declarative region of the architecture is
-- nested in the one of the context clause's STD.STANDARD), so `natural(i)`
-- and `bit(true)` are calls of those functions (4.2, 9.3.4), not type
-- conversions (9.3.6): 5 + 100 = 105 and 7. Expected values verified on
-- Vivado xsim 2025.2.1.
entity vhdl_user_function_standard_type_name_20261126 is
end entity;

architecture sim of vhdl_user_function_standard_type_name_20261126 is
  function natural(x : integer) return integer is
  begin
    return x + 100;
  end function;
  function bit(x : boolean) return integer is
  begin
    if x then
      return 7;
    end if;
    return 8;
  end function;
begin
  process is
    variable i : integer := 5;
    variable ok : boolean := true;
  begin
    if natural(i) /= 105 then
      report "natural(i) = " & integer'image(natural(i)) severity error;
      ok := false;
    end if;
    if bit(true) /= 7 then
      report "bit(true) = " & integer'image(bit(true)) severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_user_integer_physical_signed_20261126 ====
-- IEEE 1076-2008 5.2.3, 5.2.4, 16.2.2: the values of a declared integer
-- type and of a physical type are integers, negative ones included; T'LOW,
-- T'LEFT and a physical literal compare by their signed value. Values
-- verified on Vivado xsim 2025.2.1.
entity vhdl_user_integer_physical_signed_20261126 is
end entity;

architecture test of vhdl_user_integer_physical_signed_20261126 is
  type small is range -5 to 5;
  subtype small2 is small range -3 to 3;
  type dist is range -100 to 100
    units
      um;
      mm = 10 um;
    end units;
begin
  process
    variable d : dist := -7 um;
  begin
    report "A " & boolean'image(small'low < 0);
    assert small'low < 0 report "small'low < 0" severity failure;
    report "B " & boolean'image(small2'low < 0);
    assert small2'low < 0 report "small2'low < 0" severity failure;
    report "C " & boolean'image(dist'low < 0 um);
    assert dist'low < 0 um report "dist'low < 0 um" severity failure;
    report "E " & boolean'image(d < 0 um);
    assert d < 0 um report "d < 0 um" severity failure;
    report "F " & boolean'image(small'left < small'right);
    assert small'left < small'right report "small'left < small'right"
      severity failure;
    assert -2 mm < 1 um report "-2 mm < 1 um" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_user_resolved_port_driver_initial_20261127 ====
-- IEEE 1076-2019 14.7.2, 6.5.2, 14.7.3.2, 14.7.5.2: a driver starts at the
-- default value of its own signal, so a driver inside an instance whose out
-- or inout formal is associated with a user-resolved actual starts at the
-- formal's default; the actual starts at its resolution function applied to
-- its sources' driving values. A resolved formal is a source of its actual
-- whose driving value reaches the actual in the same simulation cycle.
-- s_res: resolved formal (q : out rint := 0); s_read: an out formal its
-- entity reads; s_out / s_inout: unresolved out and inout formals with
-- default 0 sharing the actual; s_nest: an out formal (default 7) whose only
-- source is a nested instance's out formal (default 0). Each actual starts
-- at 0, takes 3 in the first delta and 4 at 1 ns (Vivado xsim 2025.2.1
-- agrees; fsim used to start them at INTEGER'LEFT, and the v4 engine lost
-- the 1 ns value of s_res).
package vhdl_user_resolved_port_driver_initial_pkg is
  type int_vector is array (natural range <>) of integer;
  function sum (v : int_vector) return integer;
  subtype rint is sum integer;
end package;

package body vhdl_user_resolved_port_driver_initial_pkg is
  function sum (v : int_vector) return integer is
    variable s : integer := 0;
  begin
    for i in v'range loop
      s := s + v(i);
    end loop;
    return s;
  end function;
end package body;

use work.vhdl_user_resolved_port_driver_initial_pkg.all;
entity vhdl_urpdi_res is
  port (q : out rint := 0);
end entity;
architecture a of vhdl_urpdi_res is
begin
  process begin q <= 3; wait for 1 ns; q <= 4; wait; end process;
end architecture;

entity vhdl_urpdi_read is
  port (q : out integer := 0);
end entity;
architecture a of vhdl_urpdi_read is
  signal seen : integer := -1;
begin
  process begin q <= 3; wait for 1 ns; q <= 4; wait; end process;
  seen <= q;
end architecture;

entity vhdl_urpdi_out is
  port (q : out integer := 0);
end entity;
architecture a of vhdl_urpdi_out is
begin
  process begin q <= 3; wait for 1 ns; q <= 4; wait; end process;
end architecture;

entity vhdl_urpdi_inout is
  port (q : inout integer := 0);
end entity;
architecture a of vhdl_urpdi_inout is
begin
  process begin q <= 3; wait for 1 ns; q <= 4; wait; end process;
end architecture;

entity vhdl_urpdi_mid is
  port (p : out integer := 7);
end entity;
architecture a of vhdl_urpdi_mid is
begin
  inner : entity work.vhdl_urpdi_out port map (q => p);
end architecture;

use work.vhdl_user_resolved_port_driver_initial_pkg.all;
entity vhdl_user_resolved_port_driver_initial_20261127 is
end entity;

architecture sim of vhdl_user_resolved_port_driver_initial_20261127 is
  signal s_res, s_read, s_out, s_inout, s_nest : rint;
  signal done : boolean_vector(0 to 4) := (others => false);
begin
  u_res : entity work.vhdl_urpdi_res port map (q => s_res);
  u_read : entity work.vhdl_urpdi_read port map (q => s_read);
  u_out : entity work.vhdl_urpdi_out port map (q => s_out);
  u_inout : entity work.vhdl_urpdi_inout port map (q => s_inout);
  u_nest : entity work.vhdl_urpdi_mid port map (p => s_nest);

  checks : for k in 0 to 4 generate
    process
      impure function value return integer is
      begin
        case k is
          when 0 => return s_res;
          when 1 => return s_read;
          when 2 => return s_out;
          when 3 => return s_inout;
          when others => return s_nest;
        end case;
      end function;
    begin
      assert value = 0
        report "FAIL: actual " & integer'image(k) & " starts at "
          & integer'image(value) severity failure;
      wait on s_res, s_read, s_out, s_inout, s_nest until value /= 0;
      assert now = 0 ns and value = 3
        report "FAIL: actual " & integer'image(k) & " first value "
          & integer'image(value) & " at " & time'image(now) severity failure;
      wait on s_res, s_read, s_out, s_inout, s_nest until value /= 3;
      assert now = 1 ns and value = 4
        report "FAIL: actual " & integer'image(k) & " second value "
          & integer'image(value) & " at " & time'image(now) severity failure;
      done(k) <= true;
      wait;
    end process;
  end generate;

  process
  begin
    wait until done = (done'range => true) for 2 ns;
    assert done = (done'range => true) report "FAIL: not every actual changed"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_access_double_dereference_shaped ====
-- A selected element whose prefix is itself an element of a designated
-- object is selected from the object that access value designates (IEEE
-- 1076-2008 8.3, 8.1): `p.parent.parent` has the subtype of the PARENT
-- element, here of a record with an unconstrained element (5.3.3), and is
-- compared with null by the predefined equality of its access type (9.2.3).
-- UVVM hierarchy_linked_list_pkg: starting_node_ptr.parent.parent = null.
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 reports "Attempting to dereference
-- a dangling (deallocated) access value" though nothing is deallocated (UVVM
-- does not support xsim 2025.2.1).
entity bf_uvvm_access_double_dereference_shaped is
end entity;
architecture t of bf_uvvm_access_double_dereference_shaped is
  type t_element;
  type t_element_ptr is access t_element;
  type t_element is record
    parent : t_element_ptr;
    name : string;
  end record;
  procedure chk(variable p : in t_element_ptr; variable r : out boolean) is
  begin
    r := p.parent.parent = null;
  end procedure;
begin
  process
    variable a, b : t_element_ptr;
    variable r : boolean;
  begin
    a := new t_element'(parent => null, name => "ab");
    b := new t_element'(parent => a, name => "cd");
    chk(b, r);
    assert r report "FAIL r" severity failure;
    if b.parent.parent /= null then report "FAIL 2" severity failure; end if;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_access_element_inout_actual ====
-- An element of an object designated by an access value is a variable (IEEE
-- 1076-2008 8.3) and may be the actual of an inout variable formal; the
-- value the formal leaves is copied back into the designated object
-- (6.5.7.1, 4.2.2.2). Here the designated record has an element with an
-- unconstrained element (5.3.3), and the procedure recurses on the
-- element. UVVM hierarchy_linked_list_pkg:
-- propagate_hierarchy_level(node_ptr.next_sibling);
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 stops with a kernel FATAL_ERROR
-- (UVVM does not support xsim 2025.2.1).
package bf_uvvm_aeia_types is
  type t_alert_level is (NO_ALERT, NOTE, WARNING, ERROR, FAILURE);
  type t_attention is (REGARD, EXPECT, IGNORE);
  type t_alert_counters is array (NOTE to t_alert_level'right) of natural;
  type t_attention_counters is array (t_attention'left to t_attention'right) of natural;
  type t_alert_attention_counters is array (NOTE to t_alert_level'right) of t_attention_counters;
  type t_level_print is array (NOTE to t_alert_level'right) of boolean;
  type t_hierarchy_node is record
    name                     : string;
    alert_attention_counters : t_alert_attention_counters;
    alert_stop_limit         : t_alert_counters;
    alert_level_print        : t_level_print;
  end record;
end package;

use work.bf_uvvm_aeia_types.all;
package bf_uvvm_aeia_list is
  type t_list is protected
    procedure initialize(stop_limit : t_alert_counters);
    procedure insert_in_tree(hierarchy_node : t_hierarchy_node; parent_scope : string);
    procedure bump(level : t_alert_level; attention : t_attention);
    procedure set_top_level_stop_limit(level : t_alert_level; value : natural);
    impure function count(level : t_alert_level; attention : t_attention) return natural;
    impure function stop_limit(level : t_alert_level) return natural;
    impure function top_name return string;
  end protected;
end package;

package body bf_uvvm_aeia_list is
  type t_list is protected body
    type t_element;
    type t_element_ptr is access t_element;
    type t_element is record
      first_child  : t_element_ptr;
      next_sibling : t_element_ptr;
      parent       : t_element_ptr;
      element_data : t_hierarchy_node;
      hierarchy_level : natural;
    end record;
    variable priv_top_element_ptr : t_element_ptr;
    variable priv_num_elements    : natural := 0;
    variable priv_initialized     : boolean := false;

    procedure insert_in_tree(hierarchy_node : t_hierarchy_node; parent_scope : string) is
    begin
      if priv_top_element_ptr = null then
        priv_top_element_ptr := new t_element'(first_child => null, next_sibling => null,
          parent => null, element_data => hierarchy_node, hierarchy_level => 0);
      end if;
      priv_num_elements := priv_num_elements + 1;
    end procedure;

    procedure walk(variable node_ptr : inout t_element_ptr; depth : natural) is
    begin
      if node_ptr /= null then
        node_ptr.hierarchy_level := depth;
        if node_ptr.next_sibling /= null then
          walk(node_ptr.next_sibling, depth + 1);
        end if;
        if node_ptr.first_child /= null then
          walk(node_ptr.first_child, depth + 1);
        end if;
      end if;
    end procedure;

    procedure initialize(stop_limit : t_alert_counters) is
      variable v_base_scope : string(1 to 6) := "TB seq";
      variable v_base_node  : t_hierarchy_node(name(1 to 6)) := (
        v_base_scope,
        (others => (others => 0)),
        stop_limit,
        (others => true));
    begin
      if not priv_initialized then
        insert_in_tree(v_base_node, "");
        walk(priv_top_element_ptr, 0);
        priv_initialized := true;
      end if;
    end procedure;

    procedure bump(level : t_alert_level; attention : t_attention) is
      variable v_current_ptr : t_element_ptr := priv_top_element_ptr;
    begin
      while v_current_ptr /= null loop
        null;
        v_current_ptr := v_current_ptr.parent;
      end loop;
    end procedure;

    procedure set_top_level_stop_limit(level : t_alert_level; value : natural) is
    begin
      null;
    end procedure;

    impure function count(level : t_alert_level; attention : t_attention) return natural is
    begin
      return priv_top_element_ptr.element_data.alert_attention_counters(level)(attention);
    end function;

    impure function stop_limit(level : t_alert_level) return natural is
    begin
      return priv_top_element_ptr.element_data.alert_stop_limit(level);
    end function;

    impure function top_name return string is
    begin
      return priv_top_element_ptr.element_data.name;
    end function;
  end protected body;
end package body;

use work.bf_uvvm_aeia_types.all;
use work.bf_uvvm_aeia_list.all;
entity bf_uvvm_access_element_inout_actual is
end entity;
architecture t of bf_uvvm_access_element_inout_actual is
  shared variable tree : t_list;
begin
  process
  begin
    tree.initialize((others => 0));
    tree.bump(ERROR, REGARD);
    tree.bump(ERROR, IGNORE);
    tree.bump(ERROR, IGNORE);
    tree.set_top_level_stop_limit(ERROR, 5);
    assert tree.count(ERROR, REGARD) = 0 report "FAIL regard" severity failure;
    assert tree.stop_limit(ERROR) = 0 report "FAIL limit" severity failure;
    assert tree.top_name = "TB seq" report "FAIL name [" & tree.top_name & "]" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
