-- fsim: top=s09b_map_formals(t) top=s09c_call_formals(t) top=bf_vhdl_scalar_array_logical_runtime_slice(sim) top=bf_vhdl_scalar_left_logical_operators top=vhdl_scalar_type_declarations(sim) top=vhdl_batch57_selected_type_scope_20261013(test) top=vhdl_shadowed_standard_scalar_types(test) top=be_vhdl_shape_bounds(a) top=bf_vhdl_shaped_alias_dynamic_slice_compare(a) top=bf_vhdl_shaped_enumeration_bound_dimension_two(sim) top=bf_vhdl_shaped_enumeration_bound_to_string(sim) top=bf_vhdl_shaped_formal_constant_bounds(sim) top=bf_vhdl_shaped_formal_range_slice_actuals(sim) top=bf_vhdl_shaped_formal_slice_constant_bounds(sim) top=bf_vhdl_shaped_logic_array_equality(sim) top=bf_vhdl_shaped_slice_assign(sim) top=bf_vhdl_shaped_slice_constant_bounds_once(sim) top=bf_vhdl_shaped_unconstrained_element_array_equality(sim) top=bf_vhdl_signal_alias_attribute_range_runtime_slice(sim) top=bf_vhdl_signal_alias_other_direction_runtime_slice(sim) top=bf_vhdl_operator_result_index_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== be_h6_s09b_map_formals ====
-- IEEE 1076-2008 15.4.3, 6.5.7.2, 6.5.7.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): named port- and generic-map formals, extended (whole and individual). Gate BE H6 LRM-risk probe s09b_map_formals. Vivado xsim 2025.2.1 passes.
entity s09b_leaf is
  generic (\G.n\ : integer := 0);
  port (\P.o\ : out integer; \R.e\ : out bit_vector(0 to 1));
end entity;
architecture a of s09b_leaf is begin \P.o\ <= \G.n\; \R.e\ <= "10"; end architecture;
entity s09b_map_formals is end entity;
architecture t of s09b_map_formals is
  signal s1 : integer := 0;
  signal b : bit_vector(0 to 1);
begin
  U : entity work.s09b_leaf generic map (\G.n\ => 3) port map (\P.o\ => s1, \R.e\(0) => b(1), \R.e\(1) => b(0));
  process begin
    wait for 1 ns;
    if s1 = 3 and b = "01" then report "PASS"; else report "FAIL" & integer'image(s1); end if;
    wait;
  end process;
end architecture;


-- ==== be_h6_s09c_call_formals ====
-- IEEE 1076-2008 15.4.3, 6.5.7.1: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a named extended formal in a function call. Gate BE H6 LRM-risk probe s09c_call_formals. Vivado xsim 2025.2.1 passes.
entity s09c_call_formals is end entity;
architecture t of s09c_call_formals is
  function \Lf.q\(\A.x\ : integer; y : integer) return integer is begin return \A.x\ * 10 + y; end function;
begin
  process begin
    if \Lf.q\(y => 1, \A.x\ => 2) = 21 then report "PASS"; else report "FAIL"; end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_scalar_array_logical_runtime_slice ====
-- A logical operator with a scalar operand of the element type applies it to
-- every element of the array operand, here a slice whose bounds only run
-- time gives, and the result has that operand's index range (9.2.2).
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_scalar_array_logical_runtime_slice is end;
architecture sim of bf_vhdl_scalar_array_logical_runtime_slice is
  function lb(s : bit_vector) return integer is begin return s'left; end;
  function rl(s : std_ulogic_vector) return integer is begin return s'right; end;
begin
  process
    variable vb : bit_vector(1 to 8) := "10110100";
    variable vl : std_logic_vector(1 to 8) := "UX01ZWLH";
    variable p : integer := 5; variable q : integer := 7;
    variable r3 : bit_vector(1 to 3); variable l3 : std_logic_vector(1 to 3);
  begin
    r3 := vb(p to q) and '1';
    assert r3 = "010" report "and scalar" severity failure;
    r3 := '1' xor vb(p to q);
    assert r3 = "101" report "xor scalar left" severity failure;
    assert lb(vb(p to q) or '0') = 5 report "left bound" severity failure;
    assert (vb(p to q) or '0') = vb(p to q) report "or identity" severity failure;
    l3 := vl(p to q) and '1';
    assert l3 = "XX0" report "std_logic and" severity failure;
    l3 := '0' or vl(p to q);
    assert l3 = "XX0" report "std_logic or" severity failure;
    assert rl('1' and vl(p to q)) = 3 report "1164 result range" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_scalar_left_logical_operators ====
-- A logical operator of a scalar and an array gives an array of the array
-- operand's length, whichever operand is on the left (IEEE 1076-2008 9.2.2).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_scalar_left_logical_operators is
end entity;

architecture test of bf_vhdl_scalar_left_logical_operators is
  function copy (value : unsigned) return unsigned is
  begin
    return value;
  end function;

  signal driven : unsigned(3 downto 0);
  signal one : std_ulogic := '1';
  signal bits : signed(3 downto 0) := "0110";
  signal result : signed(3 downto 0);
begin
  result <= one xor bits;

  process
    variable count : unsigned(3 downto 0) := "0101";
    variable set : std_ulogic := '1';
    variable clear : std_ulogic := '0';
    variable target : unsigned(3 downto 0);
    variable vector : std_logic_vector(3 downto 0) := "0011";
    variable flag : bit := '1';
    variable flags : bit_vector(0 to 4) := "01010";
  begin
    target := set or count;
    assert target = "1111" report "or" severity failure;
    target := set and count;
    assert target = "0101" report "and" severity failure;
    target := clear nor count;
    assert target = "1010" report "nor" severity failure;
    target := set nand count;
    assert target = "1010" report "nand" severity failure;
    target := clear xnor count;
    assert target = "1010" report "xnor" severity failure;
    target := count xor set;
    assert target = "1010" report "right operand" severity failure;
    target := (others => '0');
    target(2 downto 0) := set xor count(2 downto 0);
    assert target = "0010" report "slice" severity failure;
    assert copy(set or count) = "1111" report "actual" severity failure;
    assert copy(set or count)'length = 4 report "length" severity failure;
    assert (set or count) = 15 report "comparison" severity failure;
    assert to_integer(set xor count) = 10 report "conversion" severity failure;
    vector := set xor vector;
    assert vector = "1100" report "vector" severity failure;
    flags := flag xor flags;
    assert flags = "10101" report "bits" severity failure;
    driven <= set xor count;
    wait for 1 ns;
    assert driven = "1010" report "signal" severity failure;
    assert result = "1001" report "concurrent" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_scalar_type_declarations ====
-- IEEE 1076-2008 5.2.3 and 5.2.5: integer and floating type declarations.
entity vhdl_scalar_type_declarations is
end entity;

architecture sim of vhdl_scalar_type_declarations is
  type small_t is range 0 to 10;
  type down_t is range 7 downto -3;
  type ratio_t is range 0.5 to 3.5;
begin
  process
    variable k : small_t := 1;
    variable d : down_t := 0;
    variable r : ratio_t := 1.0;
    variable failures : natural := 0;
  begin
    k := k + 4;
    if k /= 5 then failures := failures + 1; end if;
    if small_t'high /= 10 or small_t'low /= 0 then failures := failures + 1; end if;
    if down_t'left /= 7 or down_t'right /= -3 then failures := failures + 1; end if;
    d := d - 2;
    if d /= -2 then failures := failures + 1; end if;
    r := r * 2.5;
    if r /= 2.5 then failures := failures + 1; end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_batch57_selected_type_scope_20261013 ====
package b57_selected_type_scope_pkg is
    type value_t is array (integer range <>) of integer;
    procedure run;
end package;

package body b57_selected_type_scope_pkg is
    procedure run is
        type value_t is array (integer range <>) of bit;
        variable package_value
            : work.b57_selected_type_scope_pkg.value_t(1 to 2);
        variable local_value : value_t(1 to 2);
    begin
        package_value := (31, 32);
        local_value := ('0', '1');
        assert package_value = (31, 32)
            report "package-selected type bound to a package-body local shadow"
            severity failure;
        assert local_value = ('0', '1')
            report "the package-body local type lost its lexical binding"
            severity failure;
    end procedure;
end package body;

library work;
use work.b57_selected_type_scope_pkg.all;
entity vhdl_batch57_selected_type_scope_20261013 is
end entity;

architecture test of vhdl_batch57_selected_type_scope_20261013 is
begin
    check: process is
    begin
        run;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_shadowed_standard_scalar_types ====
-- IEEE 1076-2008 12.3, 5.2.3.1: an architecture's own `type integer is
-- range 0 to 200` and `type time is range 0 to 100` are integer types that
-- hide STD.STANDARD.INTEGER and TIME inside the architecture; each is a new
-- type of its own range, not the predefined one, and the expanded names
-- std.standard.integer and std.standard.time still denote the predefined
-- types. The signals take their initial values and the assigned values.
-- Verified on Vivado xsim 2025.2.1: PASS.
entity vhdl_shadowed_standard_scalar_types is
end entity;

architecture test of vhdl_shadowed_standard_scalar_types is
  type time is range 0 to 100;
  type integer is range 0 to 200;
  signal ut : time := 1;
  signal ui : integer := 2;
  signal st : std.standard.time := 1 ns;
  signal si : std.standard.integer := 3;
begin
  process
  begin
    assert ut = 1 and ui = 2 and st = 1 ns and si = 3
      report "initial values" severity failure;
    assert integer'high = 200 and time'high = 100
      report "shadowing ranges" severity failure;
    ut <= 5;
    ui <= 6;
    st <= 2 ns;
    si <= 4;
    wait for 1 ns;
    assert ut = 5 and ui = 6 and st = 2 ns and si = 4
      report "assigned values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_vhdl_shape_bounds ====
-- Index ranges of values whose context leaves them open (IEEE 1076-2008):
-- a named aggregate has its choices' bounds, STRING as BIT_VECTOR (9.3.3.3);
-- a concatenation of null arrays is its right operand (9.2.5); `T'(x)` of an
-- unconstrained array type T is x, with x's range (9.3.5), also as an
-- operand of "&"; `5 & 6` is an INTEGER_VECTOR of two elements (9.2.5); the
-- result of a function named by an expanded name has its own length (8.3).
package be_vhdl_shape_bounds_p is
  function f(n : natural) return bit_vector;
end package;
package body be_vhdl_shape_bounds_p is
  function f(n : natural) return bit_vector is
    variable r : bit_vector(1 to n);
  begin
    return r;
  end function;
end package body;

use work.be_vhdl_shape_bounds_p;
entity be_vhdl_shape_bounds is
end entity;
architecture a of be_vhdl_shape_bounds is
  type row_t is array (0 to 1) of integer;
  type matrix_t is array (natural range <>) of row_t;
  type iv is array (natural range <>) of integer;
  function size(v : integer_vector) return natural is
  begin
    return v'length;
  end function;
  function id(v : integer_vector) return integer_vector is
  begin
    return v;
  end function;
begin
  process
    constant c : string := (2 => 'b', 3 => 'c');
    constant b : bit_vector := (2 => '1', 3 => '0');
    variable x5 : bit_vector(5 to 6) := "10";
    variable y1 : bit_vector(1 to 2) := "01";
    constant n1 : bit_vector(3 to 2) := "";
    constant n2 : bit_vector(9 downto 10) := "";
    constant c1 : bit_vector := x5 & y1;
    constant c2 : bit_vector := n1 & n2;
    variable mx : matrix_t(0 to 0) := (0 => (1, 2));
    variable my : row_t := (3, 4);
    variable mz : matrix_t(0 to 1);
    variable ix : iv(0 to 1) := (5, 6);
    variable iz : iv(0 to 2);
    variable errors : natural := 0;
  begin
    if c'left /= 2 or c'right /= 3 or c(2) /= 'b' or c(3) /= 'c' then
      errors := errors + 1;
    end if;
    if b'left /= 2 or b'right /= 3 then
      errors := errors + 1;
    end if;
    if c1'left /= 0 or c1'right /= 3 then
      errors := errors + 1;
    end if;
    if c2'left /= 9 or c2'ascending or c2'length /= 0 then
      errors := errors + 1;
    end if;
    mz := matrix_t'(mx) & my;
    if mz(1)(1) /= 4 or mz(0)(0) /= 1 then
      errors := errors + 1;
    end if;
    iz := iv'(ix) & 7;
    if iz(0) /= 5 or iz(2) /= 7 then
      errors := errors + 1;
    end if;
    if size(5 & 6) /= 2 or id(5 & 6)(1) /= 6 then
      errors := errors + 1;
    end if;
    if be_vhdl_shape_bounds_p.f(3)'length /= 3 then
      errors := errors + 1;
    end if;
    if errors = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(errors);
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_shaped_alias_dynamic_slice_compare ====
-- IEEE 1076-2008 6.6.2, 8.5, 9.2.3, 16.8.5.2: an unconstrained formal's alias
-- sliced with run-time bounds (UVVM matching_values) compared with "/=" and
-- NUMERIC_STD std_match against another such slice. fsim either refused the
-- generic body or compared the wrong elements when one operand was a run-time
-- slice of a static-length object and the other a run-time-shaped value.
-- nvc 1.23.1 and Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_sadsc_pkg is
  function mv(constant value1 : in std_logic_vector;
              constant value2 : in std_logic_vector) return boolean;
  function eq(constant value1 : in std_logic_vector;
              constant value2 : in std_logic_vector) return boolean;
end package;
package body bf_sadsc_pkg is
  function mv(constant value1 : in std_logic_vector;
              constant value2 : in std_logic_vector) return boolean is
    alias a_value1 : std_logic_vector(value1'length - 1 downto 0) is value1;
    alias a_value2 : std_logic_vector(value2'length - 1 downto 0) is value2;
    variable n : natural := minimum(a_value1'length, a_value2'length);
  begin
    if not std_match(a_value1(n - 1 downto 0), a_value2(n - 1 downto 0)) then
      return false;
    end if;
    return true;
  end function;
  function eq(constant value1 : in std_logic_vector;
              constant value2 : in std_logic_vector) return boolean is
    alias a_value1 : std_logic_vector(value1'length - 1 downto 0) is value1;
    alias a_value2 : std_logic_vector(value2'length - 1 downto 0) is value2;
    variable n : natural := minimum(a_value1'length, a_value2'length);
  begin
    if a_value1(n - 1 downto 0) /= a_value2(n - 1 downto 0) then
      return false;
    end if;
    return true;
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.bf_sadsc_pkg.all;
entity bf_vhdl_shaped_alias_dynamic_slice_compare is end entity;
architecture a of bf_vhdl_shaped_alias_dynamic_slice_compare is
begin
  process
    variable x : std_logic_vector(7 downto 0) := "0110-1H0";
    variable y : std_logic_vector(3 downto 0) := "1110";
    variable k : natural := 5;
  begin
    assert mv(x(k downto 0), y) report "std_match 1 fail" severity failure;
    assert not mv(x(k downto 0), "0100") report "std_match 2 fail" severity failure;
    assert not eq(x(k downto 0), y) report "equal 1 fail" severity failure;
    assert eq(x(k downto 0), "-1H0") report "equal 2 fail" severity failure;
    k := 7;
    assert not mv(x(k downto 0), "01") report "std_match 3 fail" severity failure;
    assert mv(x(k downto 2), "01") report "std_match 4 fail" severity failure;
    assert not eq(x(k downto 0), "01") report "equal 3 fail" severity failure;
    assert eq(x(k downto 2), "-1") report "equal 4 fail" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_shaped_enumeration_bound_dimension_two ====
-- 'LEFT(N), 'RIGHT(N), 'LOW(N) and 'HIGH(N) of an array are values of the
-- index type of dimension N (IEEE 1076-2008 16.2.3), also when only run
-- time gives that dimension's range: TO_STRING of an enumeration bound of
-- dimension 2 is the literal, not the bits of its position.
entity bf_vhdl_shaped_enumeration_bound_dimension_two is
end entity;

architecture sim of bf_vhdl_shaped_enumeration_bound_dimension_two is
  type col is (red, green, blue, black, white, c5, c6, c7);
  type m3 is array (integer range <>, col range <>) of integer;
  type bm is array (integer range <>, bit range <>) of integer;
  function f(a, b : col; l, h : integer) return string is
    variable x : m3(l to h, b downto a);
  begin
    return to_string(x'high(2)) & " " & to_string(x'left(2)) & " "
      & to_string(x'low(2)) & " " & to_string(x'right(2)) & " "
      & to_string(x'high(1));
  end function;
  function g(a, b : bit; l : integer) return string is
    variable y : bm(l to l + 1, a to b);
  begin
    return to_string(y'left(2)) & to_string(y'high(2));
  end function;
begin
  process
  begin
    assert f(green, c6, 3, 5) = "c6 c6 green green 5"
      report "col: " & f(green, c6, 3, 5) severity failure;
    assert g('0', '1', 2) = "01" report "bit: " & g('0', '1', 2) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_shaped_enumeration_bound_to_string ====
-- A bound of an array indexed by a declared enumeration type is a value of
-- that type (IEEE 1076-2008 16.2.3), also when only run time gives the
-- array's range: TO_STRING of it is the literal's image (5.7), as for a
-- variable of the type.
entity bf_vhdl_shaped_enumeration_bound_to_string is
end entity;

architecture sim of bf_vhdl_shaped_enumeration_bound_to_string is
  type st is (s0, s1, s2, s3, s4, s5, s6, s7, s8);
  type arr is array (st range <>) of integer;
  function local_bounds(lo, hi : st) return string is
    variable w : arr(lo to hi);
    variable d : arr(hi downto lo);
  begin
    return to_string(w'left) & to_string(d'left) & to_string(w'high) & to_string(d'low);
  end function;
  function mk(lo, hi : st) return arr is
    variable w : arr(lo to hi) := (others => 0);
  begin
    return w;
  end function;
begin
  process
    variable lo : st := s3;
  begin
    assert local_bounds(s3, s8) = "s3s8s8s3"
      report "local bounds: " & local_bounds(s3, s8) severity failure;
    assert to_string(mk(lo, s6)'right) = "s6"
      report "call bound: " & to_string(mk(lo, s6)'right) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_shaped_formal_constant_bounds ====
-- IEEE 1076-2008 6.4.2.2: a constant of the unconstrained STRING subtype
-- takes the index range of its initial value. Initialized from an
-- unconstrained formal whose actual is a function result with the range
-- 9 downto 7 (4.2.2.2), it is 9 downto 7, as with a variable actual
-- (audit r25 O2: 1 to 3).
entity bf_vhdl_shaped_formal_constant_bounds is
end entity;

architecture sim of bf_vhdl_shaped_formal_constant_bounds is
  function f_id(s : string) return string is
  begin
    return s;
  end function;

  procedure check(tag : string; s : string; ok : inout boolean) is
    constant c : string := s;
  begin
    report tag & " " & integer'image(c'left) & " " & integer'image(c'right)
      & " " & boolean'image(c'ascending) & " [" & c & "]";
    if c'left /= 9 or c'right /= 7 or c'ascending or c /= "xyz"
        or c(9) /= 'x' or c(7) /= 'z' then
      report tag & ": wrong constant bounds or value" severity error;
      ok := false;
    end if;
  end procedure;
begin
  process
    variable d : string(9 downto 7) := "xyz";
    variable ok : boolean := true;
  begin
    check("function result", f_id(d), ok);
    check("variable", d, ok);
    check("function of function", f_id(f_id(d)), ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_shaped_formal_range_slice_actuals ====
-- A slice of an unconstrained formal by the range of an object whose index
-- range is the formal's, `s(x'range)`, has that range (IEEE 1076-2008 8.5,
-- 16.2.3), also when the formal's actual is a function result and the slice
-- is an actual of a function or procedure call.
use std.textio.all;

entity bf_vhdl_shaped_formal_range_slice_actuals is
end entity;

architecture sim of bf_vhdl_shaped_formal_range_slice_actuals is
  function mka(n : integer) return string is
    variable r : string(n to n + 4) := "abcde";
  begin
    return r;
  end function;
  function mkd(n : integer) return string is
    variable r : string(n + 4 downto n) := "vwxyz";
  begin
    return r;
  end function;
  function b(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right) & ":" & s;
  end function;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag, name, got, want : string) is
    begin
      if got /= want then
        report tag & " " & name & ": got " & got & ", expected " & want
          severity error;
        failures := failures + 1;
      end if;
    end procedure;
    variable shown : line;
    procedure show(s : string) is
    begin
      shown := new string'(b(s));
    end procedure;
    procedure k(tag : string; s : string) is
      variable x : string(s'range);
      variable y : string(x'range);
      alias a : string is s;
      constant want : string := b(s);
    begin
      expect(tag, "b(s(x'range))", b(s(x'range)), want);
      show(s(x'range));
      expect(tag, "show(s(x'range))", shown.all, want);
      expect(tag, "b(s(y'range))", b(s(y'range)), want);
      expect(tag, "b(s(a'range))", b(s(a'range)), want);
      x := s;
      expect(tag, "b(x(s'range))", b(x(s'range)), want);
    end procedure;
    variable va : string(7 to 11) := "abcde";
  begin
    k("variable", va);
    k("function result", mka(20));
    k("descending function result", mkd(30));
    k("variable again", va);
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_shaped_formal_slice_constant_bounds ====
-- IEEE 1076-2008 6.4.2.2, 8.5, 9.3.5: a constant of the unconstrained
-- STRING subtype initialized from an unconstrained formal sliced by its
-- own range, or from a qualified expression of it, takes the formal's
-- index range: 9 downto 7 when the actual is a function result with that
-- range (audit r26 F2: 1 to 3).
entity bf_vhdl_shaped_formal_slice_constant_bounds is
end entity;

architecture sim of bf_vhdl_shaped_formal_slice_constant_bounds is
  function f_id(s : string) return string is
  begin
    return s;
  end function;

  procedure check(tag : string; s : string; ok : inout boolean) is
    constant sliced : string := s(s'range);
    constant qualified : string := string'(s);
    procedure one(name : string; c : string) is
    begin
      report tag & " " & name & " " & integer'image(c'left) & " "
        & integer'image(c'right) & " " & boolean'image(c'ascending) & " [" & c & "]";
      if c'left /= 9 or c'right /= 7 or c'ascending or c /= "xyz"
          or c(9) /= 'x' or c(7) /= 'z' then
        report tag & " " & name & ": wrong constant bounds or value" severity error;
        ok := false;
      end if;
    end procedure;
  begin
    one("sliced", sliced);
    one("qualified", qualified);
  end procedure;
begin
  process
    variable d : string(9 downto 7) := "xyz";
    variable ok : boolean := true;
  begin
    check("function result", f_id(d), ok);
    check("variable", d, ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_shaped_logic_array_equality ====
-- Two arrays of STD_LOGIC_VECTOR are equal when their elements are (IEEE
-- 1076-2008 9.2.3), however each was built: an aggregate filling a local
-- sized by a formal, or the actual's value.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_shaped_logic_array_equality is
end entity;

architecture sim of bf_vhdl_shaped_logic_array_equality is
  type sv is array (natural range <>) of std_logic_vector(3 downto 0);
  function filled(x : sv) return boolean is
    variable r : sv(x'range) := (others => x"0");
  begin
    return x = r;
  end function;
  function ranged(x : sv) return boolean is
  begin
    return x = (x'range => x"0");
  end function;
  function differs(x : sv) return boolean is
    variable r : sv(x'range) := (others => x"0");
  begin
    return x /= r;
  end function;
begin
  process
    variable zeros : sv(2 to 3) := (x"0", x"0");
    variable other : sv(1 downto 0) := (x"0", x"5");
  begin
    assert filled(zeros) and not filled(other) report "filled" severity failure;
    assert ranged(zeros) and not ranged(other) report "ranged" severity failure;
    assert not differs(zeros) and differs(other) report "differs" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_shaped_slice_assign ====
-- Also run alone (top bf_vhdl_shaped_slice_assign) by a kernel fast-path test in tests/fixtures/vhdl/; its counters
-- are this design's: keep it a top of its own here.
-- IEEE 1076-2008 6.6.2 (object aliases), 8.5 (slice names), 10.6.2.1
-- (array assignment): a subprogram that aliases its unconstrained formal
-- with a range of its own, slices the alias with bounds computed at run
-- time and assigns whole arrays gets the elements of the actual in order,
-- all nine STD_ULOGIC values kept, whatever the directions and bounds.
-- fsim runs these slices and assignments on its own arrays (closure audit
-- item 8); this checks slices of 1 to 70 elements, ascending and
-- descending formals and aliases, actuals with nonzero bounds, and the
-- hex formatting a testbench does.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_shaped_slice_assign is
end entity;

architecture sim of bf_vhdl_shaped_slice_assign is
  function hex(v : std_logic_vector) return string is
    constant n : natural := v'length / 4;
    variable r : string(1 to n);
    variable nib : unsigned(3 downto 0);
    alias a : std_logic_vector(v'length - 1 downto 0) is v;
    constant digits : string(1 to 16) := "0123456789ABCDEF";
  begin
    for i in 0 to n - 1 loop
      nib := unsigned(a(4 * i + 3 downto 4 * i));
      if is_x(std_logic_vector(nib)) then
        r(n - i) := 'X';
      else
        r(n - i) := digits(to_integer(nib) + 1);
      end if;
    end loop;
    return r;
  end function;

  -- Element k of v counted from the left, through a descending alias.
  function nth_down(v : std_logic_vector; k : natural) return std_logic is
    alias a : std_logic_vector(v'length - 1 downto 0) is v;
    variable s : std_logic_vector(0 downto 0);
  begin
    s := a(v'length - 1 - k downto v'length - 1 - k);
    return s(0);
  end function;

  -- Elements lo to hi counted from the left, through an ascending alias,
  -- copied with a whole-array assignment.
  function part_up(v : std_logic_vector; lo, hi : natural) return std_logic_vector is
    alias a : std_logic_vector(1 to v'length) is v;
    variable r : std_logic_vector(1 to hi - lo + 1);
  begin
    r := a(lo + 1 to hi + 1);
    return r;
  end function;

  -- The same through a descending alias.
  function part_down(v : std_logic_vector; lo, hi : natural) return std_logic_vector is
    alias a : std_logic_vector(v'length - 1 downto 0) is v;
    variable r : std_logic_vector(hi - lo downto 0);
  begin
    r := a(v'length - 1 - lo downto v'length - 1 - hi);
    return r;
  end function;

  -- Equal elements, compared through unconstrained formals.
  function same(l, r : std_logic_vector) return boolean is
  begin
    return l = r;
  end function;

  function img(s : std_logic_vector) return string is
    variable r : string(1 to s'length);
    variable n : positive := 1;
  begin
    for k in s'range loop
      r(n) := std_logic'image(s(k))(2);
      n := n + 1;
    end loop;
    return r;
  end function;
begin
  process
    variable d : std_logic_vector(31 downto 0);
    variable w : std_logic_vector(70 downto 0);
    variable u : std_logic_vector(5 to 74);
    variable t : natural := 0;
  begin
    -- Formatting, many times over.
    for i in 1 to 3000 loop
      d := std_logic_vector(to_unsigned(i * 7919, 32));
      assert hex(d) = to_hstring(d) report "hex " & hex(d) & " " & to_hstring(d)
        severity failure;
      t := t + character'pos(hex(d)(8));
    end loop;
    assert t = 174428 report "count " & integer'image(t) severity failure;
    d(13 downto 10) := "U-WZ";
    assert hex(d) = to_hstring(d) report "hex with X " & hex(d) severity failure;
    -- Every value, every element.
    for k in 0 to 70 loop
      w(k) := std_logic'val((k * 5) mod 9);
    end loop;
    for k in 5 to 74 loop
      u(k) := std_logic'val((k * 2) mod 9);
    end loop;
    for k in 0 to 70 loop
      assert nth_down(w, k) = w(70 - k) report "nth_down " & integer'image(k) severity failure;
    end loop;
    for k in 0 to 69 loop
      assert nth_down(u, k) = u(5 + k) report "nth_down u " & integer'image(k) severity failure;
    end loop;
    for lo in 0 to 69 loop
      for len in 1 to 70 loop
        exit when len > 70 - lo;
        assert same(part_up(u, lo, lo + len - 1), u(5 + lo to 5 + lo + len - 1))
          report "part_up " & integer'image(lo) & " " & integer'image(len) & " "
            & img(part_up(u, lo, lo + len - 1)) severity failure;
        assert same(part_down(w, lo, lo + len - 1), w(70 - lo downto 70 - lo - len + 1))
          report "part_down " & integer'image(lo) & " " & integer'image(len) & " "
            & img(part_down(w, lo, lo + len - 1)) severity failure;
      end loop;
    end loop;
    -- A null slice (its bounds against the range's direction) and the
    -- assignment of it: no elements, and no error.
    for lo in 1 to 20 loop
      assert part_up(u, lo, lo - 1)'length = 0 report "null part_up" severity failure;
      assert part_down(w, lo, lo - 1)'length = 0 report "null part_down" severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_shaped_slice_constant_bounds_once ====
-- A STRING constant initialized from a slice of an unconstrained formal has
-- the slice's index range, its bounds evaluated once at the declaration
-- (IEEE 1076-2008 6.4.2.2, 8.5, 14.4.2.5), also when the actual is a
-- function result and the bounds call functions (one impure, without
-- parameters), convert, qualify, index or take another such constant's
-- range. (nvc and xsim both call the
-- impure bound function three times for one declaration; every other value
-- here matches both.)
entity bf_vhdl_shaped_slice_constant_bounds_once is
end entity;

architecture sim of bf_vhdl_shaped_slice_constant_bounds_once is
  function mka(n : integer) return string is
    variable r : string(n to n + 4) := "abcde";
  begin
    return r;
  end function;
  function inc(n : integer) return integer is
  begin
    return n + 1;
  end function;
  type iarr is array (0 to 1) of integer;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag, name : string; got, want : integer) is
    begin
      if got /= want then
        report tag & " " & name & ": got " & integer'image(got)
          & ", expected " & integer'image(want) severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure k(tag : string; s : string) is
      variable calls : integer := 0;
      impure function first return integer is
      begin
        calls := calls + 1;
        return s'low + calls;
      end function;
      variable ia : iarr := (s'low + 1, s'high);
      constant k1 : string := s(inc(s'low) to s'high);
      constant k2 : string := s(first to s'high);
      constant k3 : string := s(integer(ia(0)) to s'high);
      constant k4 : string := s(natural'(s'low + 1) to s'high);
      constant k5 : string := string'(s(inc(s'low) to s'high));
      constant k6 : string := s(maximum(s'low, 0) + 1 to s'high);
      constant k7 : string := s(k1'range);
    begin
      expect(tag, "calls", calls, 1);
      expect(tag, "k1'left", k1'left, s'low + 1);
      expect(tag, "k1'right", k1'right, s'high);
      expect(tag, "k2'left", k2'left, s'low + 1);
      expect(tag, "k2'right", k2'right, s'high);
      expect(tag, "k2 first", character'pos(k2(k2'left)), character'pos('b'));
      expect(tag, "k3'left", k3'left, s'low + 1);
      expect(tag, "k4'left", k4'left, s'low + 1);
      expect(tag, "k5'left", k5'left, s'low + 1);
      expect(tag, "k5'right", k5'right, s'high);
      expect(tag, "k6'left", k6'left, s'low + 1);
      expect(tag, "k6 last", character'pos(k6(s'high)), character'pos('e'));
      expect(tag, "k7'left", k7'left, s'low + 1);
      expect(tag, "k7'right", k7'right, s'high);
      expect(tag, "k7 first", character'pos(k7(k7'left)), character'pos('b'));
      expect(tag, "calls after", calls, 1);
    end procedure;
    variable va : string(7 to 11) := "abcde";
  begin
    k("variable", va);
    k("function result", mka(20));
    k("variable again", va);
    k("function result again", mka(30));
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_shaped_unconstrained_element_array_equality ====
-- Two arrays of an array type with unconstrained elements are equal when
-- they have the same number of elements and the matching elements are
-- equal (IEEE 1076-2008 9.2.3): a formal whose subtype leaves the elements
-- unconstrained compares equal to a local of the same values whose element
-- subtype is constrained, and unequal when one element differs.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_shaped_unconstrained_element_array_equality is
end entity;

architecture sim of bf_vhdl_shaped_unconstrained_element_array_equality is
  type osv is array (natural range <>) of std_logic_vector;
  function filled_equal(x : osv; b : std_ulogic) return boolean is
    variable r : osv(x'range)(7 downto 0) := (others => (others => b));
  begin
    return x = r;
  end function;
  function copies_equal(x, y : osv) return boolean is
  begin
    return x = y and not (x /= y);
  end function;
begin
  process
    variable vo, vp : osv(1 to 2)(7 downto 0);
  begin
    vo := (others => (others => '1'));
    vp := vo;
    assert filled_equal(vo, '1') report "filled copy unequal" severity failure;
    assert not filled_equal(vo, '0') report "different values equal" severity failure;
    assert copies_equal(vo, vp) report "copies unequal" severity failure;
    vp(2)(3) := '0';
    assert not filled_equal(vp, '1') report "one changed bit still equal" severity failure;
    assert not copies_equal(vo, vp) report "changed copy equal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_signal_alias_attribute_range_runtime_slice ====
-- An alias of a signal constrained by a range attribute or a discrete
-- subtype name has that range (6.6.2), and an alias of such an alias its
-- range: its slices whose bounds only run time gives, null ones too, run in
-- that direction (8.5), not in the signal's.
entity bf_vhdl_signal_alias_attribute_range_runtime_slice is
end entity;
architecture sim of bf_vhdl_signal_alias_attribute_range_runtime_slice is
  function len(v : bit_vector) return string is
  begin
    return integer'image(v'length) & "[" & to_string(v) & "]";
  end function;
  subtype iup is integer range 0 to 7;
  signal sd : bit_vector(7 downto 0) := "10110010";
  signal sa : bit_vector(0 to 7) := "10110010";
  alias a1 : bit_vector(sa'range) is sd;
  alias a3 : bit_vector(sd'reverse_range) is sd;
  alias a7 : bit_vector(iup) is sd;
  alias b0 : bit_vector(1 to 8) is sd;
  alias b1 is b0;
  function pr(signal x : in bit_vector; p, q : integer) return string is
    alias xa : bit_vector(x'reverse_range) is x;
  begin
    return len(xa(p to q)) & len(xa(q to p));
  end function;
begin
  process
    variable p : integer := 2;
    variable q : integer := 4;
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
    check(len(a1(p to q)) & len(a1(q to p)) & len(a1(4 to 3)), "3[110]0[]0[]", "range attribute");
    check(len(a3(p to q)) & len(a3(q to p)) & len(a3(4 to 3)), "3[110]0[]0[]", "reverse range");
    check(len(a7(p to q)) & len(a7(q to p)) & len(a7(4 to 3)), "3[110]0[]0[]", "subtype name");
    check(len(b1(p to q)) & len(b1(q to p)) & len(b1(4 to 3)), "3[011]0[]0[]", "alias of alias");
    check(pr(sd, p, q), "3[110]0[]", "signal parameter");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_signal_alias_other_direction_runtime_slice ====
-- An alias declared with a subtype has that subtype's index range (6.6.2):
-- a slice of it runs in the alias's direction, not in the aliased signal's
-- (8.5). Slices whose bounds only run time gives, null ones included, of
-- an alias of a signal and of a signal parameter.
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_signal_alias_other_direction_runtime_slice is
end entity;
architecture sim of bf_vhdl_signal_alias_other_direction_runtime_slice is
  signal sd : std_logic_vector(15 downto 0) := x"A5C3";
  alias sda : std_logic_vector(1 to 16) is sd;
  signal p : integer := 2;
  signal q : integer := 4;
  function ln(x : std_logic_vector) return string is
  begin
    return integer'image(x'length) & "[" & to_string(x) & "]";
  end function;
  procedure via(signal x : in std_logic_vector; lo, hi : integer; result : out integer) is
    alias xa : std_logic_vector(1 to x'length) is x;
  begin
    result := ln(xa(lo to hi))'length;
  end procedure;
begin
  process
    variable failures : natural := 0;
    variable n : integer;
  begin
    wait for 1 ns;
    if ln(sda(p to q)) /= "3[010]" then
      report "alias run-time slice: " & ln(sda(p to q)) severity error;
      failures := failures + 1;
    end if;
    if ln(sda(q to p)) /= "0[]" then
      report "alias null slice: " & ln(sda(q to p)) severity error;
      failures := failures + 1;
    end if;
    via(sd, p, q, n);
    if n /= 6 then
      report "signal parameter alias: " & integer'image(n) severity error;
      failures := failures + 1;
    end if;
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_operator_result_index_range ====
-- The index range of an operation's result is known when it is evaluated:
-- MINIMUM and MAXIMUM have the range of the operand they return (IEEE
-- 1076-2008 5.3.2.4), a concatenation of null operands that of the right
-- one, any other starts at the index subtype's 'LEFT (9.2.5), a logical
-- operation that of its left operand (9.2.2), and a STD_LOGIC_1164 shift
-- 1 to its length. A null named aggregate has the index subtype's direction
-- (9.3.3.3). Also as a constant's or a generic's value (6.4.2.2,
-- 6.5.6.2) and as a function's result (4.2.1).
package operator_result_range_pkg is
  procedure held(tag : string; x : bit_vector; left, right : integer;
    value : bit_vector; failures : inout natural);
  function id(x : bit_vector) return bit_vector;
end package;
package body operator_result_range_pkg is
  procedure held(tag : string; x : bit_vector; left, right : integer;
    value : bit_vector; failures : inout natural) is
  begin
    if x'left /= left or x'right /= right or x /= value then
      report tag & ": got " & integer'image(x'left) & " and " & integer'image(x'right)
        & " """ & to_string(x) & """, expected " & integer'image(left) & " and "
        & integer'image(right) & " """ & to_string(value) & """" severity error;
      failures := failures + 1;
    end if;
  end procedure;
  function id(x : bit_vector) return bit_vector is
  begin
    return x;
  end function;
end package body;

use work.operator_result_range_pkg.all;
entity operator_result_range_generic is
  generic (tag : string; g : bit_vector; left, right : integer; value : bit_vector);
end entity;
architecture sim of operator_result_range_generic is
begin
  process
    variable failures : natural := 0;
  begin
    held(tag, g, left, right, value, failures);
    assert failures = 0 report "FAIL" severity failure;
    wait;
  end process;
end architecture;

-- A generic without an actual has its default's range (6.5.6.2, 9.3.2).
library ieee;
use ieee.std_logic_1164.all;
use work.operator_result_range_pkg.all;
entity operator_result_range_default is
  generic (g : bit_vector := "101"; one : std_logic_vector := "1");
end entity;
architecture sim of operator_result_range_default is
  function ones(x : std_logic_vector) return natural is
    variable n : natural := 0;
  begin
    for i in x'range loop
      if x(i) = '1' then
        n := n + 1;
      end if;
    end loop;
    return n + 10 * x'left;
  end function;
begin
  process
    variable failures : natural := 0;
  begin
    held("default of a generic", g, 0, 2, "101", failures);
    assert failures = 0 and ones(one) = 1
      report "FAIL: one-element default of a generic" severity failure;
    wait;
  end process;
end architecture;

-- An open UNSIGNED port has its actual's index range (6.5.6.3), read by index.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity operator_result_range_port is
  port (p : in unsigned; l, r : in integer);
end entity;
architecture sim of operator_result_range_port is
  procedure bounds(x : unsigned; l, r : integer) is
  begin
    assert x'left = l and x'right = r and x(l) = '1' and x(r) = '1'
      report "FAIL: open UNSIGNED port has " & integer'image(x'left) & ", "
        & integer'image(x'right) severity failure;
  end procedure;
begin
  process
  begin
    wait for 1 ns;
    bounds(p, l, r);
    wait;
  end process;
end architecture;

-- A generic constant has the index range of the value a function returns.
entity operator_result_range_returned is
  generic (tag : string; g : bit_vector; l, r : integer);
end entity;
architecture sim of operator_result_range_returned is
begin
  assert g'left = l and g'right = r
    report "FAIL: generic from " & tag & " has " & integer'image(g'left) & ", "
      & integer'image(g'right) severity failure;
end architecture;

-- A numeric_std shift of a one-element UNSIGNED returns 0 downto 0, one of a
-- null UNSIGNED NAU, 0 downto 1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity operator_result_range_numeric is
end entity;
architecture sim of operator_result_range_numeric is
  constant cu : unsigned(9 downto 4) := "100110";
  constant turned : unsigned := cu(5 downto 5) ror 2;
  function one_shifted(x : unsigned) return unsigned is
  begin
    return x(3 to 3) srl 0;
  end function;
  constant none : unsigned(3 downto 4) := "";
  constant none_shifted : unsigned := none sll 1;
  signal one : unsigned(3 downto 3) := "1";
  signal three : unsigned(2 to 4) := "101";
  type bits is array (natural range <>) of bit;
  type reals is array (integer range <>) of real;
  constant b : bit_vector(9 downto 2) := "10100101";
  constant q : bit_vector(2 to 6) := "01000";
  constant r : reals(3 downto 0) := (1.5, 2.5, 3.5, 4.5);
  function converted(n : integer) return bit_vector is
  begin
    return bit_vector(bits(b(n + 2 downto n)));
  end function;
  function shifted(n : integer) return bit_vector is
  begin
    return b(n + 2 downto n) sll 0;
  end function;
  function lesser(n : integer) return bit_vector is
  begin
    return minimum(q(n + 1 to n + 3), q(4 to 6)) and "000";
  end function;
begin
  a : entity work.operator_result_range_port port map (one, 3, 3);
  c : entity work.operator_result_range_port port map (three, 2, 4);
  d : entity work.operator_result_range_returned
    generic map ("a conversion", converted(3), 5, 3);
  e : entity work.operator_result_range_returned
    generic map ("a shift", shifted(3), 5, 3);
  f : entity work.operator_result_range_returned
    generic map ("an AND of a MINIMUM", lesser(3), 4, 6);
  process
    procedure numbered(tag : string; x : unsigned) is
    begin
      assert x'left = 0 and x'right = 0 and not x'ascending and x = "1"
        report "FAIL: " & tag & " has " & integer'image(x'left) severity failure;
    end procedure;
    variable wu : unsigned(1 to 4) := "1011";
    variable z : integer := 3;
    procedure ranged(tag : string; x : bit_vector; l, r : integer) is
    begin
      assert x'left = l and x'right = r
        report "FAIL: actual " & tag & " has " & integer'image(x'left) & ", "
          & integer'image(x'right) severity failure;
    end procedure;
  begin
    ranged("conversion", bit_vector(bits(b(z + 2 downto z))), 5, 3);
    ranged("one-element conversion", bit_vector(bits(b(z downto z))), 3, 3);
    ranged("shift", b(z + 2 downto z) sll 1, 5, 3);
    ranged("AND", b(z + 2 downto z) and "101", 5, 3);
    ranged("AND of a MINIMUM", lesser(z), 4, 6);
    assert none_shifted'left = 0 and none_shifted'right = 1
      report "FAIL: shift of a null UNSIGNED" severity failure;
    assert r(3 downto 2) /= (r(z downto 3) & (-0.25))
      report "FAIL: negated REAL element of a concatenation" severity failure;
    numbered("numeric shift constant", turned);
    numbered("numeric shift result", one_shifted(wu));
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.operator_result_range_pkg.all;
entity bf_vhdl_operator_result_index_range is
end entity;
architecture sim of bf_vhdl_operator_result_index_range is
  constant ca : bit_vector(9 downto 4) := "100110";
  constant cb : bit_vector(2 to 7) := "101100";
  constant least : bit_vector := minimum(cb(3 to 5), ca(8 downto 6));
  constant masked : bit_vector := id(ca(8 downto 6)) xor cb(3 to 5);
  function null_result return bit_vector is
  begin
    return ca(6 downto 9) & cb(5 to 2);
  end function;
  function logical_result(n : integer) return bit_vector is
  begin
    return ca(n + 2 downto n) xor id(ca(8 downto 6));
  end function;
  -- A function's result keeps the range of a package operator and of a
  -- concatenation of a type with a descending index subtype.
  function logic_result(x : std_logic_vector) return std_logic_vector is
  begin
    return "110" and x(3 to 5);
  end function;
  subtype down_index is integer range 31 downto 0;
  type down_vector is array (down_index range <>) of bit;
  constant cd : down_vector(9 downto 4) := "100110";
  function joined_result return down_vector is
  begin
    return cd(8 downto 8) & (cd(8 downto 6) sll 1);
  end function;
  -- An evaluated constant has its value's range with its direction: one
  -- element, none, and the package functions' own result ranges.
  -- A converted operand of a concatenation has the target's type, whose
  -- index subtype gives the result its range (9.2.5, 9.3.6).
  type positive_vector is array (positive range <>) of bit;
  function id(x : positive_vector) return positive_vector is
  begin
    return x;
  end function;
  constant one_down : bit_vector := ca(8 downto 8);
  constant one_up   : bit_vector := cb(3 to 3);
  constant null_down : bit_vector := ca(6 downto 9);
  constant null_up   : bit_vector := cb(5 to 2);
  constant cl : std_logic_vector(2 to 7) := "101100";
  constant sliced : bit_vector := ca(7 downto 4);
  alias renamed : bit_vector is sliced;
  constant logic_shift : std_logic_vector := cl sll 1;
  -- Only the evaluation of these initial values gives their ranges.
  function text_id(x : string) return string is
  begin
    return x;
  end function;
  constant letters : string(3 to 8) := "behcfa";
  constant null_text : string := minimum(text_id(letters(6 to 3)), letters(4 to 6));
  constant qualified_text : string := string'(text_id(letters(4 to 6)));
  constant converted_text : string := string(text_id(letters(5 to 6)));
  constant called_null : bit_vector := id(ca(6 downto 9));
  constant least_null : bit_vector := minimum(ca(8 downto 6), id(cb(5 to 2)));
begin
  u : entity work.operator_result_range_generic
    generic map ("generic xor", id(ca(8 downto 6)) xor cb(3 to 5), 8, 6, "010");
  v : entity work.operator_result_range_generic
    generic map ("generic &", ("" & cb(5 to 2)) & id(ca(8 downto 6)), 0, 2, "001");
  w : entity work.operator_result_range_generic
    generic map ("generic maximum", maximum(ca(8 downto 6), cb(3 to 5)), 3, 5, "011");
  x : entity work.operator_result_range_generic
    generic map ("null generic", id(ca(6 downto 9)), 6, 9, "");
  y : entity work.operator_result_range_default;
  z : entity work.operator_result_range_numeric;
  process
    variable failures : natural := 0;
    variable n : integer := 3;
    procedure of_formals(fa, fb : bit_vector) is
      constant joined : bit_vector := fa(9) & fa(6 downto 9);
    begin
      held("element & null slice", joined, 0, 0, "1", failures);
      held("null slice & element", fb(5 to 2) & fa(9), 0, 0, "1", failures);
    end procedure;
    procedure shifted(tag : string; x : std_logic_vector; length : natural) is
    begin
      if x'left /= 1 or x'right /= length then
        report tag & ": got " & integer'image(x'left) & " and "
          & integer'image(x'right) severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure nested(x : std_logic_vector) is
    begin
      if x'left /= 4 or x'right /= 4 or x /= "1" then
        report "nested qualified slice: got " & integer'image(x'left) severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure element_joined(x : std_logic_vector) is
    begin
      if x'left /= 0 or x'right /= 0 or x /= "1" then
        report "qualified null slice & element: got " & integer'image(x'left) & " and "
          & integer'image(x'right) severity error;
        failures := failures + 1;
      end if;
    end procedure;
    variable one : std_logic_vector(8 downto 8) := "1";
    variable cv : std_logic_vector(2 to 7) := "101100";
    procedure converted_joined(name : string; x : positive_vector) is
    begin
      if x'left /= 1 or x'right /= x'length or not x'ascending then
        report name & ": got " & integer'image(x'left) & " and " & integer'image(x'right) severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure joined(x : down_vector) is
    begin
      if x'left /= 31 or x'right /= 28 or x'ascending or x /= "0010" then
        report "joined result: got " & integer'image(x'left) & " and "
          & integer'image(x'right) severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    held("minimum", minimum(ca(8 downto 6), cb(3 to 5)), 8, 6, "001", failures);
    held("maximum", maximum(ca(8 downto 6), cb(3 to 5)), 3, 5, "011", failures);
    held("null minimum", minimum(ca(6 downto 7), cb), 6, 7, "", failures);
    held("run-time maximum", maximum(cb(n - 1 to n), ca(6 downto 6)), 2, 3, "10", failures);
    held("null & null", ca(6 downto 9) & cb(5 to 2), 5, 2, "", failures);
    held("run-time and", cb(n to 5) and id(ca(8 downto 6)), 3, 5, "001", failures);
    held("constant minimum", least, 8, 6, "001", failures);
    held("constant xor", masked, 8, 6, "010", failures);
    held("null result", null_result, 5, 2, "", failures);
    held("logical result", logical_result(6), 8, 6, "000", failures);
    shifted("logic result", logic_result(cv), 3);
    held("alias of a constant", renamed, 7, 4, "0110", failures);
    nested(std_logic_vector'(std_logic_vector'(cl(n + 1 to n + 1))));
    joined(joined_result);
    converted_joined("two conversions", positive_vector(id(ca)) & positive_vector(id(cb)));
    converted_joined("conversion of a call", positive_vector(id(cb)) & positive_vector'("101"));
    converted_joined("conversion of a static value", positive_vector(id(cb)) & positive_vector(cb));
    held("conversion to BIT_VECTOR", id(cb) & bit_vector(id(positive_vector(cb(2 to 3)))), 0, 7, "10110010", failures);
    of_formals(ca, cb);
    shifted("one-element shift", one ror 1, 1);
    element_joined(std_logic_vector'(one(6 downto 9) & one(8)));
    assert not one_down'ascending and one_up'ascending
      report "FAIL: direction of a one-element constant" severity failure;
    assert null_down'length = 0 and null_down'left = 6 and null_down'right = 9 and not null_down'ascending
      report "FAIL: null descending constant" severity failure;
    assert null_up'length = 0 and null_up'left = 5 and null_up'right = 2 and null_up'ascending
      report "FAIL: null ascending constant" severity failure;
    assert logic_shift'left = 1 and logic_shift'right = cl'length and logic_shift'ascending
      report "FAIL: range of a STD_LOGIC_1164 shift constant" severity failure;
    assert null_text'left = 6 and null_text'right = 3 and null_text'length = 0
      report "FAIL: null STRING constant" severity failure;
    assert qualified_text'left = 4 and qualified_text'right = 6 and qualified_text(4) = 'e' and qualified_text = "ehc"
      report "FAIL: STRING constant of a qualified call" severity failure;
    assert converted_text'left = 5 and converted_text'right = 6 and converted_text = "hc"
      report "FAIL: STRING constant of a converted call" severity failure;
    held("null called constant", called_null, 6, 9, "", failures);
    held("null minimum constant", least_null, 5, 2, "", failures);
    held("null aggregate", bit_vector'(7 downto 9 => '1'), 9, 7, "", failures);
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
