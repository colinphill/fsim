-- fsim: top=bf_vhdl_null_slice_targets top=bf_vhdl_null_vector_literal_actuals(a) top=bf_vhdl_null_vector_values top=e5_null_scalar_ranges(test) top=m43_null_target_rhs_evaluated(t) top=vhdl_batch57_null_range_aggregate_20261013(test) top=vhdl_null_literal_vector_actual_20261128(sim) top=vhdl_null_range_low_high(t) top=vhdl_null_range_low_high_static(t) top=vhdl_null_slice_dynamic_target_20261128(sim) top=vhdl_null_slice_values(sim) top=be_r5_vhdl_numeric_match_order(a) top=be_r5_vhdl_numeric_metavalue_relations(a) top=bf_vhdl_numeric_bit_literal_elements top=bf_vhdl_numeric_port_record_element_actual(sim) top=bf_vhdl_numeric_scalar_logical_runtime_slice_bounds(sim) top=bf_vhdl_numeric_std_logical_runtime_slice_bounds(sim) top=bf_vhdl_numeric_vector_conversions top=d8_numeric_bit_eq_width(tb) top=d8_numeric_std_concat_width(tb) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_null_slice_targets ====
-- IEEE 1076-2008 8.5, 10.6.2.1: an assignment to a null slice evaluates its value, a function result of run-time length
-- too, and changes nothing when that value has no elements.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_null_slice_targets is
end entity;

architecture sim of bf_vhdl_null_slice_targets is
begin
  process
    variable calls : natural := 0;

    function plain(v : std_logic_vector) return std_logic_vector is
    begin
      return v;
    end function;

    impure function counted(v : std_logic_vector) return std_logic_vector is
      variable r : std_logic_vector(v'length - 1 downto 0);
    begin
      calls := calls + 1;
      r := v;
      return r;
    end function;

    impure function text(s : string) return string is
    begin
      calls := calls + 1;
      return s;
    end function;

    variable v : std_logic_vector(4 downto 0) := "10101";
    variable t : string(1 to 3) := "abc";
    variable n : integer := -1;
  begin
    v(-1 downto 0) := plain(v(-1 downto 0));
    v(-1 downto 0) := counted(v(-1 downto 0));
    assert calls = 1 severity failure;
    v(n downto 0) := counted(v(n downto 0));
    assert calls = 2 severity failure;
    v(-1 downto 0) := counted(v(n downto 0));
    assert calls = 3 severity failure;
    v(-1 downto 0) := "";
    t(1 to 0) := text(t(1 to n + 1));
    assert calls = 4 severity failure;
    assert v = "10101" and t = "abc" severity failure;
    v := counted(v);
    assert v = "10101" and calls = 5 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_null_vector_literal_actuals ====
-- IEEE 1076-2008 4.2.2.1, 9.3.2, 15.8: a null string or bit string literal is
-- a legal actual of an unconstrained formal: the formal is a null array. Its
-- 'LENGTH is 0, a loop over its range runs no iteration, and it equals every
-- other null array of its type (9.2.3).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_null_vector_literal_actuals is
end entity;

architecture a of bf_vhdl_null_vector_literal_actuals is
  function ones (v : bit_vector) return natural is
    variable n : natural := 0;
  begin
    for i in v'range loop
      if v(i) = '1' then
        n := n + 1;
      end if;
    end loop;
    return n;
  end function;

  function size (v : std_ulogic_vector) return natural is
  begin
    return v'length;
  end function;

  function same (x, y : std_ulogic_vector) return boolean is
  begin
    return x = y;
  end function;

  procedure measure (v : in bit_vector; n : out natural) is
  begin
    n := v'length + 10 * ones(v);
  end procedure;
begin
  process
    variable n : natural;
  begin
    assert ones(b"") = 0 report "null bit string" severity failure;
    assert ones("") = 0 report "null string" severity failure;
    assert ones(b"101") = 2 report "bit string" severity failure;
    assert size(b"") = 0 and size(x"") = 0 report "null length" severity failure;
    assert size("UX0") = 3 report "length" severity failure;
    assert same(b"", b"") report "null arrays" severity failure;
    assert not same(b"", b"0") report "null and one" severity failure;
    measure(b"", n);
    assert n = 0 report "null procedure actual" severity failure;
    measure(b"11", n);
    assert n = 22 report "procedure actual" severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_null_vector_values ====
-- Null arrays through conversions, returns, assignments and actuals (IEEE 1076-2008 5.3.2.2, 9.3.6, 10.6.2.1).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_null_vector_values is end entity;
architecture sim of bf_vhdl_null_vector_values is
  function same(v : signed) return signed is
  begin
    return v;
  end function;
  function plain(v : unsigned) return std_logic_vector is
    variable t : unsigned(v'range) := v;
  begin
    return std_logic_vector(t);
  end function;
  function direct(v : unsigned) return std_logic_vector is
  begin
    return std_logic_vector(v);
  end function;
  -- The value in the target's length; a null one when either is null.
  function fit(value, target : signed) return signed is
    alias a : signed(value'length - 1 downto 0) is value;
    variable v : signed(target'length - 1 downto 0) := (others => '0');
  begin
    if value'length = 0 or target'length = 0 then
      return v;
    end if;
    v(a'length - 1 downto 0) := a;
    return v;
  end function;
  function fit(value, target : unsigned) return unsigned is
  begin
    return unsigned(fit(signed(value), signed(target)));
  end function;
  function widen(v : std_logic_vector; size : natural) return std_logic_vector is
    variable result : std_logic_vector(size - 1 downto 0) := (others => '0');
  begin
    if v'length /= 0 then
      result(v'length - 1 downto 0) := v;
    end if;
    return result;
  end function;
begin
  process
    variable calls : natural := 0;
    impure function empty_signed return signed is
      variable result : signed(-1 downto 0);
    begin
      calls := calls + 1;
      return result;
    end function;
    variable n : signed(-1 downto 0);
    variable u : unsigned(0 downto 1);
    variable s : std_logic_vector(-1 downto 0);
    variable k : signed(3 downto 0) := "0101";
    variable w : signed(5 downto 0);
  begin
    n := same(n);
    assert direct(u) = s and direct(u)'length = 0 and direct("110") = "110" severity failure;
    n := fit(k, n);
    u := fit(unsigned(k), u);
    w := fit(k, w);
    assert n'length = 0 and fit(unsigned(k), u)'length = 0 and w = 5 severity failure;
    w := fit(n, w);
    assert w = 0 and fit(unsigned(k), unsigned(w)) = 5 severity failure;
    n := empty_signed;
    s := std_logic_vector(empty_signed);
    assert calls = 2 and n'length = 0 and s'length = 0 severity failure;
    assert std_logic_vector(u) = s and plain(u) = s and plain("101") = "101" severity failure;
    assert widen(std_logic_vector(n), 4) = "0000" and widen(std_logic_vector(k), 6) = "000101" severity failure;
    assert widen(std_logic_vector(same(n)), 2) = "00" and widen(plain(u) & '1', 2) = "01" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e5_null_scalar_ranges ====
-- IEEE 1076-2008 5.2.1: "A range constraint is compatible with a subtype if
-- each bound of the range belongs to the subtype or if the range constraint
-- defines a null range." Each range below is null, so it is compatible with
-- its type mark's subtype although its bounds lie outside it; the subtypes
-- keep their bounds ('LEFT, 'RIGHT). Vivado xsim 2025.2.1 accepts it and
-- prints:
--   a 0 -1
--   b 1 0
--   c -1 0
--   s4 300 5
--   v 0 -1
package e5_null_scalar_ranges_pkg is
  subtype a is natural range 0 to -1;
  subtype b is positive range 1 to 0;
end package;

use work.e5_null_scalar_ranges_pkg.all;

entity e5_null_scalar_ranges is
end entity;

architecture test of e5_null_scalar_ranges is
  subtype c is natural range -1 downto 0;
  subtype by is integer range 0 to 255;
  subtype s4 is by range 300 to 5;
begin
  process
    variable v : natural range 0 to -1;
  begin
    report "a " & integer'image(a'left) & " " & integer'image(a'right);
    report "b " & integer'image(b'left) & " " & integer'image(b'right);
    report "c " & integer'image(c'left) & " " & integer'image(c'right);
    report "s4 " & integer'image(s4'left) & " " & integer'image(s4'right);
    report "v " & integer'image(v'subtype'left) & " "
      & integer'image(v'subtype'right);
    assert a'left = 0 and a'right = -1 and b'left = 1 and b'right = 0
      and c'left = -1 and c'right = 0 and s4'left = 300 and s4'right = 5
      and v'subtype'left = 0 and v'subtype'right = -1
      report "wrong null range bounds" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m43_null_target_rhs_evaluated ====
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 9.3.4: the value of an assignment to a
-- null target, and a null actual, is still evaluated, so every function it
-- calls runs, including a parameterless call, TO_01, TO_X01, a reduction of
-- a null operand and the operands of a concatenation of null arrays. A
-- value whose result its null length decides is evaluated too: a relation
-- (9.2.3), TO_STRING (5.7), an array attribute of a function call (16.2.3),
-- fixed_pkg FIND_LEFTMOST and STD_MATCH (G.4), and NUMERIC_STD TO_INTEGER
-- (16.8.5) (F-K-V125). Confirmed on Vivado xsim 2025.2.1.
-- The warnings follow the IEEE package bodies: fixed_pkg TO_01 of a null
-- operand warns (fixed_generic_pkg-body :3242-3247), and NUMERIC_STD TO_01
-- warns "NUMERIC_STD.TO_01: null detected, returning NAU", TO_INTEGER
-- "NUMERIC_STD.TO_INTEGER: null detected, returning 0" (:3030) and STD_MATCH of
-- null vectors (through fixed_pkg STD_MATCH, fixed_generic_pkg-body :2026)
-- "NUMERIC_STD.STD_MATCH: null detected, returning FALSE" (numeric_std-body
-- :3676-3728), which xsim's own NUMERIC_STD does not print.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_pkg.all;

entity m43_null_target_rhs_evaluated is
end entity m43_null_target_rhs_evaluated;

architecture t of m43_null_target_rhs_evaluated is
  signal sn : std_logic_vector(1 to 0);
begin
  process
    variable cnt : integer := 0;
    variable nv : std_logic_vector(1 to 0);
    variable nu : unsigned(1 to 0);
    variable nf : ufixed(-1 downto 0);
    variable r : std_ulogic;
    variable v1 : std_logic_vector(0 to 0);
    variable b : boolean;
    variable s1 : string(1 to 1);
    variable i : integer;
    impure function sidev(k : integer) return std_logic_vector is
      variable e : std_logic_vector(1 to 0);
    begin
      cnt := cnt + k;
      return e;
    end function;
    impure function sideu(k : integer) return unsigned is
      variable e : unsigned(1 to 0);
    begin
      cnt := cnt + k;
      return e;
    end function;
    impure function sidef(k : integer) return ufixed is
      variable e : ufixed(-1 downto 0);
    begin
      cnt := cnt + k;
      return e;
    end function;
    impure function side0 return std_logic_vector is
      variable e : std_logic_vector(1 to 0);
    begin
      cnt := cnt + 64;
      return e;
    end function;
    procedure p(x : std_logic_vector) is
    begin
      cnt := cnt + 100 * x'length;
    end procedure;
  begin
    nv := sidev(1);
    assert cnt = 1 report "variable target: " & integer'image(cnt) severity error;
    sn <= sidev(2);
    assert cnt = 3 report "signal target: " & integer'image(cnt) severity error;
    nf := to_01(sidef(4));
    assert cnt = 7 report "fixed TO_01: " & integer'image(cnt) severity error;
    nu := to_01(sideu(8));
    assert cnt = 15 report "numeric_std TO_01: " & integer'image(cnt) severity error;
    p(sidev(16));
    assert cnt = 31 report "null actual: " & integer'image(cnt) severity error;
    r := and sidev(32);
    assert cnt = 63 and r = '1' report "reduction: " & integer'image(cnt) severity error;
    nv := side0;
    assert cnt = 127 report "parameterless call: " & integer'image(cnt) severity error;
    nv := to_x01(sidev(128));
    assert cnt = 255 report "TO_X01: " & integer'image(cnt) severity error;
    nv := sidev(256) & sidev(512);
    assert cnt = 1023 report "concatenation: " & integer'image(cnt) severity error;
    v1 := side0 & '1';
    assert cnt = 1087 and v1 = "1" report "parameterless call in a concatenation: " & integer'image(cnt) severity error;
    b := sidev(2048) = "";
    assert cnt = 3135 and b report "relation: " & integer'image(cnt) severity error;
    s1 := "x" & to_string(sidev(4096));
    assert cnt = 7231 and s1 = "x" report "TO_STRING: " & integer'image(cnt) severity error;
    i := sidev(8192)'length;
    assert cnt = 15423 and i = 0 report "attribute: " & integer'image(cnt) severity error;
    i := find_leftmost(sidef(16384), '1');
    assert cnt = 31807 and i = -1 report "fixed FIND_LEFTMOST: " & integer'image(cnt) severity error;
    b := std_match(sidef(32768), nf);
    assert cnt = 64575 and not b report "fixed STD_MATCH: " & integer'image(cnt) severity error;
    i := to_integer(sideu(65536));
    assert cnt = 130111 and i = 0 report "TO_INTEGER: " & integer'image(cnt) severity error;
    wait for 1 ns;
    assert sn'length = 0 severity error;
    if cnt = 130111 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;


-- ==== vhdl_batch57_null_range_aggregate_20261013 ====
entity vhdl_batch57_null_range_aggregate_20261013 is
end entity;

architecture test of vhdl_batch57_null_range_aggregate_20261013 is
    type Empty_String_T is array (1 to 0) of character;
    type Empty_Rows_T is array (1 to 1) of Empty_String_T;
    signal value : integer_vector(2 to 1);
    signal empty_rows : Empty_Rows_T;

    impure function null_element_effect return integer is
    begin
        assert false
            report "a null-range scalar association was evaluated"
            severity failure;
        return 77;
    end function;
begin
    check: process is
        variable local_value : integer_vector(2 to 1);
        variable local_copy : integer_vector(2 to 1);
    begin
        value <= (2 to 1 => 77);
        value <= (2 to 1 => null_element_effect);
        value <= (others => null_element_effect);
        local_value := (others => null_element_effect);
        local_copy := local_value;
        value <= local_copy;
        empty_rows <= (1 => "");
        assert local_value'length = 0 and local_copy'length = 0
            report "null-range variable assignment or copy changed bounds"
            severity failure;
        assert empty_rows'length = 1
            report "zero-storage row lost its constrained outer range"
            severity failure;
        assert value'length = 0
            report "null range aggregate did not produce a null array"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_null_literal_vector_actual_20261128 ====
-- IEEE 1076-2019 9.3.2, 9.3.3.3, 5.3.2.2, 16.2.3: a null string literal ""
-- associated with an unconstrained BIT_VECTOR or STRING formal is a
-- positional aggregate with no elements; the formal takes its null range
-- and 'LENGTH is 0. fsim used to reject the BIT_VECTOR form at run time
-- (FSIM-ELAB-VHARRAYATTR-001). Vivado xsim 2025.2.1 prints every length 0.
entity vhdl_null_literal_vector_actual_20261128 is
end entity;
architecture sim of vhdl_null_literal_vector_actual_20261128 is
  function len_bits (v : bit_vector) return natural is
  begin
    return v'length;
  end function;
  function len_text (v : string) return natural is
  begin
    return v'length;
  end function;
  constant c_bits : natural := len_bits("");
  constant c_text : natural := len_text("");
begin
  process
    variable v : natural;
  begin
    v := len_bits("");
    wait for 1 ns;
    report "v=" & integer'image(v) & " bits=" & integer'image(len_bits(""))
      & " text=" & integer'image(len_text("")) & " c_bits="
      & integer'image(c_bits) & " c_text=" & integer'image(c_text);
    assert v = 0 and len_bits("") = 0 and c_bits = 0
      report "FAIL: null BIT_VECTOR actual" severity failure;
    assert len_text("") = 0 and c_text = 0
      report "FAIL: null STRING actual" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_null_range_low_high ====
-- IEEE 1076-2008 16.2.2, 16.2.3: T'LOW is T'LEFT for an ascending range and
-- T'RIGHT for a descending one, T'HIGH the other bound; for a null range
-- (5 to 2, 2 downto 5) 'LOW is 5 and 'HIGH is 2, never the bounds' minimum
-- and maximum. Static and dynamic scalar and array subtypes, objects, a
-- formal, a floating-point subtype and a case choice (the constants, generic
-- actual and signal bound the specialization folds:
-- vhdl_null_range_low_high_static). Values confirmed on Vivado xsim
-- 2025.2.1.
entity vhdl_null_range_low_high is
end entity;

architecture t of vhdl_null_range_low_high is
  subtype nsub is integer range 5 to 2;
  subtype nd is integer range 2 downto 5;
  type arr is array (integer range <>) of bit;
  subtype na is arr(5 to 2);
  subtype nad is arr(2 downto 5);
  subtype nr is real range 5.0 to 2.0;
  constant ca : bit_vector(5 to 2) := (others => '0');
  function f(v : bit_vector) return string is
  begin
    return integer'image(v'low) & " " & integer'image(v'high) & " "
      & integer'image(v'left) & " " & integer'image(v'right) & " "
      & integer'image(v'length);
  end function;
  procedure check(name : string; low, high : integer) is
  begin
    assert low = 5 and high = 2
      report name & ": " & integer'image(low) & " " & integer'image(high)
      severity failure;
  end procedure;
begin
  process
    variable lo : integer := 5;
    variable hi : integer := 2;
    variable va : bit_vector(lo to hi);
    variable vd : bit_vector(hi downto lo);
    subtype ds is integer range lo to hi;
    subtype dd is integer range hi downto lo;
    variable i1, i2 : integer;
    variable x : integer := 5;
    variable hit : boolean := false;
  begin
    check("S nsub", nsub'low, nsub'high);
    check("S nd", nd'low, nd'high);
    check("S na", na'low, na'high);
    check("S nad", nad'low, nad'high);
    check("S ca", ca'low, ca'high);
    check("D va", va'low, va'high);
    check("D vd", vd'low, vd'high);
    i1 := ds'low; i2 := ds'high;
    check("D ds", i1, i2);
    i1 := dd'low; i2 := dd'high;
    check("D dd", i1, i2);
    assert f(ca) = "5 2 5 2 0" report "F ca: " & f(ca) severity failure;
    assert f(va) = "5 2 5 2 0" report "F va: " & f(va) severity failure;
    assert nr'low = 5.0 and nr'high = 2.0
      report "R nr: " & real'image(nr'low) & " " & real'image(nr'high)
      severity failure;
    case x is
      when nsub'low => hit := true;
      when others => hit := false;
    end case;
    assert hit report "K case: other" severity failure;
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_null_range_low_high_static ====
-- IEEE 1076-2008 16.2.2: T'LOW is T'LEFT for an ascending range and T'RIGHT
-- for a descending one, T'HIGH the other bound; for the null range 5 to 2
-- 'LOW is 5 and 'HIGH is 2, never the bounds' minimum and maximum. The
-- values elaboration folds: constants, a package constant, a generic actual
-- and a signal's index bound. Values confirmed on Vivado xsim 2025.2.1.
package vhdl_null_range_low_high_static_p is
  subtype nsub is integer range 5 to 2;
  constant pk : integer := nsub'low;
  constant ph : integer := nsub'high;
end package;

use work.vhdl_null_range_low_high_static_p.all;
entity vhdl_null_range_low_high_static_g is
  generic (g : integer := 0);
end entity;

architecture t of vhdl_null_range_low_high_static_g is
begin
  process
  begin
    assert g = 5 report "G g: " & integer'image(g) severity failure;
    wait;
  end process;
end architecture;

use work.vhdl_null_range_low_high_static_p.all;
entity vhdl_null_range_low_high_static is
end entity;

architecture t of vhdl_null_range_low_high_static is
  constant c1 : integer := nsub'low;
  constant c2 : integer := nsub'high;
  signal sv : bit_vector(nsub'low to nsub'low);
begin
  u : entity work.vhdl_null_range_low_high_static_g generic map (g => nsub'low);

  process
  begin
    assert c1 = 5 and c2 = 2
      report "C c1 c2: " & integer'image(c1) & " " & integer'image(c2)
      severity failure;
    assert pk = 5 and ph = 2
      report "P pk ph: " & integer'image(pk) & " " & integer'image(ph)
      severity failure;
    assert sv'left = 5 report "B sv: " & integer'image(sv'left)
      severity failure;
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_null_slice_dynamic_target_20261128 ====
-- IEEE 1076-2019 8.5, 10.5.2.1, 10.6.2.1: a slice whose bounds differ by a
-- constant that makes it null (`x(m to m - 1)`) is a null slice whatever
-- the run-time value of m; a null value ("") assigned to it, by a variable
-- or a signal assignment, matches its length and changes nothing. fsim used
-- to reject both assignments (FSIM-ELAB-HIR-001). Vivado xsim 2025.2.1
-- leaves x = "1011", s = "1011" and st = "abc".
entity vhdl_null_slice_dynamic_target_20261128 is
end entity;
architecture sim of vhdl_null_slice_dynamic_target_20261128 is
  signal s : bit_vector(0 to 3) := "1011";
  signal n : integer := 2;
begin
  process
    variable x : bit_vector(0 to 3) := "1011";
    variable m : integer := 1;
    variable st : string(1 to 3) := "abc";
  begin
    x(m to m - 1) := "";
    st(m + 1 to m) := "";
    s(n to n - 1) <= "";
    wait for 1 ns;
    report "x=" & to_string(x) & " st=" & st & " s=" & to_string(s);
    assert x = "1011" report "FAIL: variable null slice" severity failure;
    assert st = "abc" report "FAIL: string null slice" severity failure;
    assert s = "1011" report "FAIL: signal null slice" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_null_slice_values_20261128 ====
-- IEEE 1076-2008 8.5: a slice whose discrete range is a null range is a
-- null slice; its bounds need not belong to the index range of the prefix
-- (X(5 to 4) of an X(0 to 3)). A null slice is a value of no elements: as
-- the actual of an unconstrained formal it has LENGTH 0 (4.2.2.2), a
-- recursive call on V(V'LEFT + 1 to V'RIGHT) ends on it, and it adds no
-- element to a concatenation (9.2.5). Values from the LRM, confirmed on
-- Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_null_slice_values is
end entity;

architecture sim of vhdl_null_slice_values is
  function len(v : std_logic_vector) return natural is
  begin
    return v'length;
  end function;
  function ones(v : std_logic_vector) return natural is
  begin
    if v'length = 0 then
      return 0;
    end if;
    if v(v'left) = '1' then
      return 1 + ones(v(v'left + 1 to v'right));
    end if;
    return ones(v(v'left + 1 to v'right));
  end function;
  function total(v : integer_vector) return integer is
  begin
    if v'length = 0 then
      return 0;
    end if;
    return v(v'left) + total(v(v'left + 1 to v'right));
  end function;
begin
  process
    variable x : std_logic_vector(0 to 3) := "1011";
    variable d : std_logic_vector(7 downto 0) := "11001010";
    variable iv : integer_vector(1 to 4) := (1, 2, 3, 4);
    variable y : std_logic_vector(0 to 3);
    variable failures : natural := 0;
    procedure check(condition : boolean; what : string) is
    begin
      if not condition then
        report "FAIL " & what severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    check(len(x(5 to 4)) = 0, "out-of-range null actual length");
    check(len(x(2 to 1)) = 0, "in-range null actual length");
    check(len(d(0 downto 1)) = 0, "descending null actual length");
    check(x(3 to 2)'length = 0, "null slice length");
    check(ones(x) = 3, "recursive ones");
    check(total(iv) = 10, "recursive total");
    check(total(iv(4 to 3)) = 0, "null actual total");
    y := x(0 to 1) & x(5 to 4) & x(2 to 3);
    check(y = "1011", "concatenation");
    x(3 to 2) := "";
    check(x = "1011", "after null assignment");
    if failures = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_numeric_match_order ====
-- IEEE 1076-2019 16.8.5: NUMERIC_STD "?<", "?<=", "?>", "?>=" of UNSIGNED and
-- SIGNED operands of different lengths, and the mixed forms with an integer,
-- which the body converts by TO_UNSIGNED / TO_SIGNED (R, L'LENGTH) (C.57-C.60:
-- 17 truncates to "0001"); a metavalue gives 'X' (gate BE R5, next-gate-found
-- entry 114). Vivado xsim 2025.2.1 prints PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity be_r5_vhdl_numeric_match_order is end entity;
architecture a of be_r5_vhdl_numeric_match_order is
  signal lhs : signed(3 downto 0) := "1110";
  signal rhs : signed(3 downto 0) := "0001";
  signal less : std_ulogic;
begin
  less <= lhs ?< rhs;
  process
    variable s1 : signed(3 downto 0) := "1110";
    variable s2 : signed(5 downto 0) := "000001";
    variable u1 : unsigned(3 downto 0) := "1110";
    variable u2 : unsigned(3 downto 0) := "0001";
    variable ux : unsigned(3 downto 0) := "1X01";
  begin
    wait for 1 ns;
    assert less = '1' report "signal ?<" severity failure;
    assert (s1 ?< s2) = '1' and (s1 ?>= s2) = '0' report "signed" severity failure;
    assert (u1 ?<= u2) = '0' and (u1 ?> u2) = '1' report "unsigned" severity failure;
    assert (s1 ?< 3) = '1' report "signed integer" severity failure;
    assert (u2 ?< 17) = '0' report "unsigned natural truncated" severity failure;
    assert (ux ?< u2) = 'X' report "metavalue" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_numeric_metavalue_relations ====
-- IEEE 1076-2019 16.8.5, NUMERIC_STD body C.23-C.48: the relations compare
-- TO_01 (L, 'X') and TO_01 (R, 'X'). 'L' and 'H' are '0' and '1' without a
-- warning; any other metavalue warns and "=" and the orderings return FALSE,
-- "/=" TRUE (gate BE R5 found issue F-BE-R5-EQX: "=" returned TRUE for equal
-- metavalue elements). Vivado xsim 2025.2.1 agrees except "/=", which it
-- returns FALSE without the body's warning; the body wins.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity be_r5_vhdl_numeric_metavalue_relations is end entity;
architecture a of be_r5_vhdl_numeric_metavalue_relations is
begin
  process
    variable u : unsigned(7 downto 0) := "XXXXXXXX";
    variable v : unsigned(7 downto 0) := "XXXXXXXX";
    variable h : unsigned(7 downto 0) := "0000000H";
    variable one : unsigned(7 downto 0) := "00000001";
    variable two : unsigned(7 downto 0) := "00000010";
    variable z : unsigned(3 downto 0) := "00Z0";
    variable k : unsigned(3 downto 0) := "0000";
    variable l : signed(3 downto 0) := "L0H1";
    variable p : signed(5 downto 0) := "000011";
    variable s : signed(3 downto 0) := "X01X";
  begin
    assert not (u = v) report "= metavalue" severity failure;
    assert not (u = "XXXXXXXX") report "= metavalue literal" severity failure;
    assert u /= v report "/= metavalue" severity failure;
    assert not (s = s) report "signed = metavalue" severity failure;
    assert not (z = k) and z /= k and not (z < k) report "Z" severity failure;
    assert h = one and not (h /= one) report "H is 1" severity failure;
    assert h < two and not (h >= two) report "H ordering" severity failure;
    assert l = p report "signed L H" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_numeric_bit_literal_elements ====
-- IEEE 1076-2008 9.3.2, 9.3.3: a string literal is a value of NUMERIC_BIT's SIGNED and UNSIGNED types in a record or
-- array aggregate, as of any one-dimensional array of BIT.
library ieee;
use ieee.numeric_bit.all;

entity bf_vhdl_numeric_bit_literal_elements is
end entity;

architecture sim of bf_vhdl_numeric_bit_literal_elements is
  type fields is record
    u : unsigned(3 downto 0);
    s : signed(3 downto 0);
    n : integer;
  end record;
  type table is array (natural range <>) of unsigned(3 downto 0);
  constant c : fields := ("1010", "1110", 3);
  constant t : table := ("0001", "0010", x"C");
begin
  process
    variable v : fields;
  begin
    v := (u => "0110", s => "0111", n => 1);
    wait for 1 ns;
    v.u := v.u + 1;
    assert c.u = 10 and c.s = -2 and v.u = 7 and v.s = 7 report "record" severity failure;
    assert t(0) = 1 and t(1) = 2 and t(2) = 12 report "array" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_numeric_port_record_element_actual ====
-- A port of NUMERIC_STD's unconstrained UNSIGNED or SIGNED associated in
-- whole with an element of a record signal takes that element's index
-- range (IEEE 1076-2008 6.5.6.3, 6.5.7.1): its length, its bounds and the
-- whole value pass both ways.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_numeric_port_record_element_actual_leaf is
  port (
    i : in unsigned;
    o : out unsigned;
    si : in signed;
    so : out signed;
    lengths : out integer_vector(0 to 3));
end entity;

architecture sim of bf_vhdl_numeric_port_record_element_actual_leaf is
begin
  o <= i + 1;
  so <= -si;
  lengths <= (i'length, o'length, si'left, so'right);
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_numeric_port_record_element_actual is
end entity;

architecture sim of bf_vhdl_numeric_port_record_element_actual is
  type rec is record
    c : unsigned(4 downto 1);
    d : unsigned(4 downto 1);
    s : signed(5 downto 0);
    t : signed(5 downto 0);
  end record;
  signal r : rec := (c => "0110", d => (others => '0'), s => to_signed(-7, 6), t => (others => '0'));
  signal lengths : integer_vector(0 to 3);
begin
  leaf : entity work.bf_vhdl_numeric_port_record_element_actual_leaf
    port map (i => r.c, o => r.d, si => r.s, so => r.t, lengths => lengths);
  process
  begin
    wait for 1 ns;
    assert lengths = (4, 4, 5, 0)
      report "lengths: " & to_string(lengths(0)) & " " & to_string(lengths(1))
        & " " & to_string(lengths(2)) & " " & to_string(lengths(3))
      severity failure;
    assert r.d = "0111" report "r.d = " & to_string(r.d) severity failure;
    assert r.t = to_signed(7, 6) report "r.t = " & to_string(r.t) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_numeric_scalar_logical_runtime_slice_bounds ====
-- NUMERIC_STD's logical operators with a STD_ULOGIC operand return
-- UNSIGNED(L and STD_ULOGIC_VECTOR(R)), the STD_LOGIC_1164 result 1 to
-- L'LENGTH; NUMERIC_BIT's return UNSIGNED(L and BIT_VECTOR(R)), the
-- predefined operator's array operand range (9.2.2, 16.8.5). Operands are
-- slices whose bounds only run time gives.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_numeric_scalar_logical_runtime_slice_bounds is
end entity;
architecture sim of bf_vhdl_numeric_scalar_logical_runtime_slice_bounds is
  function rg(x : ieee.numeric_std.unsigned) return string is
  begin
    return integer'image(x'left) & ":" & integer'image(x'right) & "=" & to_string(x);
  end function;
  function rb(x : ieee.numeric_bit.unsigned) return string is
  begin
    return integer'image(x'left) & ":" & integer'image(x'right);
  end function;
  signal p : integer := 2;
  signal q : integer := 4;
begin
  process
    variable u : ieee.numeric_std.unsigned(7 downto 0) := "01010010";
    variable b : ieee.numeric_bit.unsigned(7 downto 0) := "01010010";
    variable failures : natural := 0;
    procedure check(got, want, tag : string) is
    begin
      if got /= want then
        report tag & ": got " & got & ", expected " & want severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    wait for 1 ns;
    check(rg(u(q downto p) or '1'), "1:3=111", "numeric_std array or scalar");
    check(rg('0' and u(q downto p)), "1:3=000", "numeric_std scalar and array");
    check(rg(u(q downto p) xor '1'), "1:3=011", "numeric_std xor scalar");
    check(rg(u(q downto p) and u(q - 1 downto p - 1)), "2:0=000", "numeric_std array and array");
    check(rb(ieee.numeric_bit."or"(b(q downto p), '1')), "4:2", "numeric_bit array or scalar");
    check(rb(ieee.numeric_bit."and"('1', b(q downto p))), "4:2", "numeric_bit scalar and array");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_numeric_std_logical_runtime_slice_bounds ====
-- NUMERIC_STD's logical operators of UNSIGNED and SIGNED return a value whose
-- range is L'LENGTH-1 downto 0 (16.8.5), also of slices whose bounds only run
-- time gives; STD_LOGIC_1164's return 1 to L'LENGTH (16.7).
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity bf_vhdl_numeric_std_logical_runtime_slice_bounds is end;
architecture sim of bf_vhdl_numeric_std_logical_runtime_slice_bounds is
  function lu(s : unsigned) return integer is begin return s'left * 10 + s'right; end;
  function lg(s : signed) return integer is begin return s'left * 10 + s'right; end;
  function ll(s : std_ulogic_vector) return integer is begin return s'left * 10 + s'right; end;
begin
  process
    variable u8 : unsigned(7 downto 0) := x"B4"; variable g8 : signed(7 downto 0) := x"B4";
    variable l8 : std_ulogic_vector(7 downto 0) := x"B4";
    variable k : integer := 1; variable m : integer := 3; variable p : integer := 5; variable q : integer := 7;
    variable r : unsigned(2 downto 0);
  begin
    assert lu(u8(q downto p) and u8(m downto k)) = 20 report "unsigned and" severity failure;
    assert lu(not u8(q downto p)) = 20 report "unsigned not" severity failure;
    assert lg(g8(q downto p) or g8(m downto k)) = 20 report "signed or" severity failure;
    assert lg(not g8(q downto p)) = 20 report "signed not" severity failure;
    assert ll(l8(q downto p) xor l8(m downto k)) = 13 report "1164 xor" severity failure;
    r := u8(q downto p) xor u8(m downto k);
    assert r = "111" report "unsigned xor value" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_numeric_vector_conversions ====
-- Array types whose element types are closely related are closely related (IEEE 1076-2008 9.3.6):
-- every numeric type is related to every other, so a conversion converts each element, between
-- REAL and INTEGER elements also, and checks it against the target's element subtype.
entity bf_vhdl_numeric_vector_conversions is
end entity;
architecture test of bf_vhdl_numeric_vector_conversions is
  type integer_table is array (natural range <>) of integer;
  type real_table is array (natural range <>) of real;
  type count_table is array (positive range <>) of natural;
  signal last : real_vector(1 to 2) := (0.0, 0.0);

  function total(v : real_vector) return real is
    variable result : real := 0.0;
  begin
    for i in v'range loop
      result := result + v(i);
    end loop;
    return result;
  end function;
  function total(v : count_table) return integer is
    variable result : integer := 0;
  begin
    for i in v'range loop
      result := result + v(i) * i;
    end loop;
    return result;
  end function;
begin
  process
    variable whole : integer_vector(0 to 2) := (3, 4, 5);
    variable exact : real_vector(0 to 2) := (1.4, 2.6, 9.9);
    variable table : integer_table(2 downto 0) := (7, 8, 9);
    variable values : real_table(1 to 3);
    variable counts : count_table(1 to 3);
    variable numbered : real_vector(1 to 3) := (1.4, 2.6, 9.9);
  begin
    exact := real_vector(whole);
    assert exact = (3.0, 4.0, 5.0) report "real_vector of integers" severity failure;
    exact := (1.4, 2.6, 9.9);
    whole := integer_vector(exact);
    assert whole = (1, 3, 10) report "integer_vector of reals" severity failure;
    values := real_table(table);
    assert values = (7.0, 8.0, 9.0) report "real_table of integers" severity failure;
    table := integer_table(values);
    assert table(2) = 7 and table(0) = 9 report "integer_table of reals" severity failure;
    counts := count_table(numbered);
    assert counts = (1, 3, 10) report "count_table of reals" severity failure;
    assert total(real_vector(whole)) = 14.0 report "actual of type real_vector" severity failure;
    assert total(count_table(numbered)) = 1 + 6 + 30 report "actual of type count_table" severity failure;
    assert total(real_vector(integer_vector(exact))) = 14.0 report "nested" severity failure;
    last <= real_vector(whole(1 to 2));
    wait for 1 ns;
    assert last = (3.0, 10.0) report "a slice" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_numeric_bit_eq_width ====
-- IEEE 1076-2019 12.3, 16.8.5.3: NUMERIC_BIT declares "=" and "/=" for its
-- UNSIGNED and SIGNED (also against NATURAL / INTEGER), hiding the predefined
-- array equality: operands of different widths compare as numbers.
library ieee;
use ieee.numeric_bit.all;

entity d8_numeric_bit_eq_width is
end entity;

architecture tb of d8_numeric_bit_eq_width is
begin
    process
        variable b : unsigned(7 downto 0) := to_unsigned(5, 8);
        variable s : signed(7 downto 0) := to_signed(-3, 8);
        variable n : natural := 5;
    begin
        assert b = 5 severity failure;
        assert b = n severity failure;
        assert b = to_unsigned(5, 4) severity failure;
        assert not (b /= 5) severity failure;
        assert s = -3 severity failure;
        assert s = to_signed(-3, 16) severity failure;
        assert s /= 3 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_numeric_std_concat_width ====
-- IEEE 1076-2019 9.2.5, 16.8.5.3: the result of NUMERIC_STD "+" or "/" of a
-- NATURAL and an UNSIGNED operator expression (a concatenation, a logical
-- operator) has the length of the UNSIGNED operand.
library ieee;
use ieee.numeric_std.all;

entity d8_numeric_std_concat_width is
end entity;

architecture tb of d8_numeric_std_concat_width is
begin
    process
        variable u4 : unsigned(3 downto 0) := to_unsigned(3, 4);
        variable u6 : unsigned(5 downto 0) := to_unsigned(1, 6);
        variable u10 : unsigned(9 downto 0);
        variable q : unsigned(9 downto 0);
    begin
        u10 := 7 + (u6 & u4);
        assert u10 = to_unsigned(7 + 19, 10) severity failure;
        -- The result has the 6-element length of its UNSIGNED operand, so
        -- the target is an UNSIGNED(5 downto 0) (10.5.2.1).
        u6 := 7 + (u6 and u6);
        assert u6 = to_unsigned(8, 6) severity failure;
        q := 100 / ("000000" & u4);
        assert q = to_unsigned(33, 10) severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
