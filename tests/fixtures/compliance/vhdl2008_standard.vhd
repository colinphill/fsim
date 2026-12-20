-- fsim: top=bf_vhdl_signal_array_of_arrays_formals top=m41_signal_formal_array_part_actual(test) top=vhdl_signal_formals(sim) top=bf_vhdl_signed_slice_to_integer(sim) top=bf_vhdl_slice_constant_bounds_at_declaration(sim) top=bf_vhdl_slice_of_range_attribute_slice_actual(sim) top=bf_vhdl_slice_signal_formal_element(sim) top=m40_slice_element_of_text_and_access(test) top=m45_slice_bound_user_plus(t) top=vhdl_slice_element_index_20261126(sim) top=bf_vhdl_standard_enumeration_views_of_formals(sim) top=bf_vhdl_standard_literal_homographs top=bf_vhdl_standard_vector_subtype_bounds(sim) top=d8_standard_edge_with_ieee(test) top=m42_standard_enumeration_subtype_default(test) top=m45_standard_array_conversion_shaped(a) top=m45_standard_array_subtype_conversion(a) top=vhdl_standard_enumeration_range_left_20261127(sim) top=vhdl_standard_named_user_types(t) top=bf_vhdl_two_state_copy_unwritten_formals(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_signal_array_of_arrays_formals ====
-- Signal formals whose type is an unconstrained array of unconstrained arrays (IEEE 1076-2008
-- 4.2.2.3, 5.3.2.2): both index ranges are the actual's, also where an element is passed on to
-- a function with an unconstrained formal, and for actuals of different shapes.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_signal_array_of_arrays_formals is end entity;
architecture test of bf_vhdl_signal_array_of_arrays_formals is
  type rows is array (natural range <>) of unsigned;
  function text(value : std_logic_vector) return string is
  begin
    return to_string(value);
  end function;
  function text(value : unsigned) return string is
  begin
    return text(std_logic_vector(value)) & ":" & integer'image(value'left);
  end function;
  function second(value : rows) return string is
  begin
    return text(value(value'low + 1)) & "/" & integer'image(value'length);
  end function;
  procedure check(signal source : in rows; expected : in string) is
  begin
    assert second(source) = expected
      report second(source) & " expected " & expected severity error;
    assert source(source'low)'length = source'element'length
      report "element length" severity error;
  end procedure;
  signal narrow : rows(0 to 1)(3 downto 0) := (x"1", x"3");
  signal wide : rows(2 to 4)(0 to 7) := (x"0F", x"A5", x"C3");
begin
  process is
  begin
    check(narrow, "0011:3/2");
    check(wide, "10100101:0/3");
    wide(3) <= x"5A";
    narrow <= (x"7", x"8");
    wait for 1 ns;
    check(narrow, "1000:3/2");
    check(wide, "01011010:0/3");
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m41_signal_formal_array_part_actual ====
-- IEEE 1076-2008 4.2.2.3, 4.2.2.2, 8.5: a slice or an array record element
-- of a signal is a signal actual for a signal-class formal of a function or
-- a procedure; an unconstrained formal takes the actual's index range, and
-- the subprogram reads the part's elements, range and attributes.
-- Values verified on Vivado xsim 2025.2.1.
entity m41_signal_formal_array_part_actual is
end entity;

architecture test of m41_signal_formal_array_part_actual is
    type rec is record
        v : bit_vector(3 downto 0);
        b : bit;
    end record;
    signal s : bit_vector(7 downto 0) := x"A5";
    signal r : rec := ("1100", '1');

    function cnt(signal x : bit_vector) return integer is
        variable c : integer := 0;
    begin
        for i in x'range loop
            if x(i) = '1' then
                c := c + 1;
            end if;
        end loop;
        return c;
    end function;

    procedure count(signal x : bit_vector; variable c : out integer;
                    variable left : out integer) is
        variable k : integer := 0;
    begin
        for i in x'range loop
            if x(i) = '1' then
                k := k + 1;
            end if;
        end loop;
        c := k;
        left := x'left;
    end procedure;
begin
    process
        variable c1, c2, c3, l1, l2, l3 : integer;
    begin
        wait for 1 ns;
        assert cnt(s(7 downto 4)) = 2 report "function slice" severity failure;
        assert cnt(s) = 4 report "function whole" severity failure;
        assert cnt(r.v) = 2 report "function record element" severity failure;
        count(s(7 downto 4), c1, l1);
        count(s, c2, l2);
        count(r.v, c3, l3);
        assert c1 = 2 and l1 = 7 report "procedure slice" severity failure;
        assert c2 = 4 and l2 = 7 report "procedure whole" severity failure;
        assert c3 = 2 and l3 = 3 report "procedure record element" severity failure;
        s <= x"0F";
        wait for 0 ns;
        count(s(3 downto 0), c1, l1);
        assert c1 = 4 and l1 = 3 report "procedure low slice" severity failure;
        report "S " & integer'image(cnt(s(3 downto 0))) & " " & integer'image(c3)
            & " " & integer'image(l3);
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_signal_formals ====
-- IEEE 1076-2008 4.2.2.3: signal-class procedure formals denote the actual.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_signal_formals_pkg is
  procedure pulse(signal s : out std_ulogic; constant width : time);
  procedure wait_edge(signal clk : in std_ulogic; constant count : positive);
end package;

package body vhdl_signal_formals_pkg is
  procedure pulse(signal s : out std_ulogic; constant width : time) is
  begin
    s <= '1';
    wait for width;
    s <= '0';
  end procedure;

  procedure wait_edge(signal clk : in std_ulogic; constant count : positive) is
  begin
    for i in 1 to count loop
      wait until rising_edge(clk);
    end loop;
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_signal_formals_pkg.all;

entity vhdl_signal_formals is
end entity;

architecture sim of vhdl_signal_formals is
  signal clk : std_ulogic := '0';
  signal a, b : std_ulogic := '0';
  signal done : boolean := false;
  signal edges : natural := 0;
begin
  clk <= not clk after 5 ns when not done;

  count_edges : process (clk)
  begin
    if rising_edge(clk) then
      edges <= edges + 1;
    end if;
  end process;

  stim : process
    variable failures : natural := 0;
  begin
    pulse(a, 3 ns);
    wait for 0 ns;  -- the final driver update matures one delta later
    if a /= '0' or now /= 3 ns then failures := failures + 1; end if;
    pulse(b, 7 ns);
    wait for 0 ns;
    if b /= '0' or now /= 10 ns then failures := failures + 1; end if;
    wait_edge(clk, 3);
    -- Rising edges at 5, 15, 25 ns: the third after 10 ns is at 35 ns.
    if now /= 35 ns then failures := failures + 1; end if;
    if a'last_event /= 32 ns then failures := failures + 1; end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    done <= true;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_signed_slice_to_integer ====
-- A slice of a SIGNED is a SIGNED (IEEE 1076-2008 8.5): TO_INTEGER of it
-- is the two's complement value of the slice (NUMERIC_STD, NUMERIC_BIT).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_signed_slice_to_integer is
end entity;

architecture sim of bf_vhdl_signed_slice_to_integer is
  function low_pair(s : signed) return integer is
  begin
    return to_integer(s(s'right + 1 downto s'right));
  end function;
begin
  process
    variable s : signed(7 downto 0) := "11111010";
  begin
    assert to_integer(s(1 downto 0)) = -2
      report "slice: " & integer'image(to_integer(s(1 downto 0))) severity failure;
    assert to_integer(s(7 downto 7)) = -1 report "one bit" severity failure;
    assert to_integer(s(4 downto 2)) = -2 report "middle" severity failure;
    assert low_pair(s) = -2 report "formal slice" severity failure;
    assert to_integer(s(6 downto 0)) = -6 report "wide" severity failure;
    report "PASS";
    wait;
  end process;
  bit_signed : block is
    use ieee.numeric_bit.all;
  begin
    process
      variable b : ieee.numeric_bit.signed(5 downto 0) := ('0', '1', '1', '1', '0', '1');
    begin
      assert ieee.numeric_bit.to_integer(b(3 downto 1)) = -2
        report "numeric_bit" severity failure;
      wait;
    end process;
  end block;
end architecture;


-- ==== bf_vhdl_slice_constant_bounds_at_declaration ====
-- IEEE 1076-2008 6.4.2.2, 8.5, 14.4.2.5: a STRING constant initialized
-- from a slice of an unconstrained formal has the range the slice had when
-- the declaration was elaborated, its initial value evaluated once: later
-- changes to the variables in the slice's bounds do not change it, and an
-- impure function in a bound runs once (audit r28 F1/F1b: the range
-- followed the variables, and the function ran twice). xsim agrees on
-- procedure p, where nvc too follows the variables; on q, nvc stops on a
-- second evaluation's range and xsim calls the function three times.
entity bf_vhdl_slice_constant_bounds_at_declaration is
end entity;

architecture sim of bf_vhdl_slice_constant_bounds_at_declaration is
begin
  process
    variable failures : integer := 0;
    variable va : string(7 to 11) := "abcde";

    procedure expect(tag : string; got, want : integer) is
    begin
      report tag & " " & integer'image(got);
      if got /= want then
        report tag & ": got " & integer'image(got) & ", expected " & integer'image(want)
          severity error;
        failures := failures + 1;
      end if;
    end procedure;

    procedure p(s : string) is
      variable lo : integer := s'low + 1;
      variable hi : integer := s'high;
      constant c : string := s(lo to hi);
      constant q : string := string'(s(lo to hi));
    begin
      expect("p c'left", c'left, 8);
      expect("p q'left", q'left, 8);
      lo := lo + 1;
      hi := hi - 1;
      expect("p c'left after", c'left, 8);
      expect("p c'right after", c'right, 11);
      expect("p q'left after", q'left, 8);
      lo := 1;
      expect("p c'low", c'low, 8);
      expect("p c'high", c'high, 11);
      expect("p c(8)", character'pos(c(8)), character'pos('b'));
      expect("p c(11)", character'pos(c(11)), character'pos('e'));
    end procedure;

    procedure q(s : string) is
      variable calls : integer := 0;
      impure function first return integer is
      begin
        calls := calls + 1;
        return s'low + calls;
      end function;
      constant c : string := s(first to s'high);
    begin
      expect("q calls", calls, 1);
      expect("q c'left", c'left, 8);
      expect("q c'length", c'length, 4);
      expect("q c(8)", character'pos(c(8)), character'pos('b'));
    end procedure;
  begin
    p(va);
    q(va);
    if failures = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_slice_of_range_attribute_slice_actual ====
-- A slice of a slice by a range attribute, passed to a formal or assigned
-- (IEEE 1076-2008 8.5): its bounds are positions in the inner slice's index
-- range, which the attribute's prefix gives when it is evaluated.
entity bf_vhdl_slice_of_range_attribute_slice_actual is
end entity;

architecture sim of bf_vhdl_slice_of_range_attribute_slice_actual is
  subtype T is bit_vector;
  type int_array is array (natural range <>) of integer;
  constant c24 : T(2 to 4) := "011";
  function img(v : T) return string is
  begin
    return integer'image(v'left) & "," & integer'image(v'right) & " " & to_string(v);
  end function;
  function img(v : int_array) return string is
    variable r : string(1 to 64);
    variable n : natural := 0;
  begin
    for i in v'range loop
      n := n + 1;
      r(n) := character'val(character'pos('0') + v(i));
    end loop;
    return integer'image(v'left) & "," & integer'image(v'right) & " " & r(1 to n);
  end function;
  procedure check(tag, got, want : string) is
  begin
    assert got = want report tag & ": got " & got & ", want " & want severity failure;
  end procedure;
begin
  process
    variable v8 : T(1 to 8) := "10110100";
    variable i8 : int_array(1 to 8) := (1, 0, 1, 1, 0, 1, 0, 0);
    procedure u(f : T; x : T; fi : int_array) is
      alias af : T(f'range) is f;
      variable tu : T(1 to 8) := (others => '0');
    begin
      check("f(x'range)(3 to 3)", img(f(x'range)(3 to 3)), "3,3 1");
      check("af(x'range)(3 to 3)", img(af(x'range)(3 to 3)), "3,3 1");
      check("v8(x'range)(3 to 4)", img(v8(x'range)(3 to 4)), "3,4 11");
      check("fi(x'range)(3 to 4)", img(fi(x'range)(3 to 4)), "3,4 11");
      check("f(x'reverse_range)", img(f(x'range)(x'left to x'left)), "2,2 0");
      tu(c24'range) := af(c24'range);
      check("tu(c24'range) := af(c24'range)", img(tu), "1,8 00110000");
    end procedure;
    variable x24 : T(2 to 4);
  begin
    u(v8, x24, i8);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_slice_signal_formal_element ====
-- IEEE 1076-2008 4.2.2.3: a signal formal associated with a slice of its
-- actual (`va(2 downto 1)`) passes an element of itself (`h(0)`) on as a
-- signal actual: that element is the corresponding element of the slice
-- (`va(1)`), read and waited on as such.
entity bf_vhdl_slice_signal_formal_element is
end entity;

architecture sim of bf_vhdl_slice_signal_formal_element is
  signal va : bit_vector(3 downto 0) := "0010";
  procedure leaf(signal b : in bit; variable seen : out bit; variable woke : out time) is
  begin
    seen := b;
    wait on b for 20 ns;
    woke := now;
  end procedure;
  procedure mid(signal h : in bit_vector(1 downto 0); variable s0, s1 : out bit;
                variable w0 : out time) is
    variable ignored : time;
  begin
    leaf(h(0), s0, w0);
    leaf(h(1), s1, ignored);
  end procedure;
begin
  va <= "0000" after 5 ns;
  process
    variable s0, s1 : bit;
    variable w0 : time;
  begin
    mid(va(2 downto 1), s0, s1, w0);
    -- h(0) is va(1) ('1', changes at 5 ns); h(1) is va(2) ('0').
    if s0 = '1' and s1 = '0' and w0 = 5 ns then
      report "PASS";
    else
      report "FAIL s0=" & bit'image(s0) & " s1=" & bit'image(s1) & " w0=" & time'image(w0);
    end if;
    wait;
  end process;
end architecture;


-- ==== m40_slice_element_of_text_and_access ====
-- IEEE 1076-2008 8.4, 8.5: a slice name denotes the elements of its prefix
-- whose indices lie in its discrete range, with that range as its index
-- range, so `p(a to b)(i)` is the element p(i) of the object the prefix
-- denotes when i lies in a to b. Here the prefix is the object an access
-- value of an unconstrained array type designates (8.3), a STRING variable,
-- a STRING constant and the STRING a STD.TEXTIO.LINE designates (16.4),
-- with static and run-time slice bounds and indices, read and written.
-- Values verified on Vivado xsim 2025.2.1.
use std.textio.all;

entity m40_slice_element_of_text_and_access is
end entity;

architecture test of m40_slice_element_of_text_and_access is
    type int_array is array (natural range <>) of integer;
    type int_array_ptr is access int_array;
begin
    process
        variable u : int_array_ptr := new int_array'(-10, -20, -30, -40);
        variable l : line := new string'("hello");
        variable s : string(1 to 5) := "hello";
        constant c : string := "world";
        variable i : integer := 2;
    begin
        assert u(1 to i)(i) = -30 report "u(1 to i)(i)" severity failure;
        assert u(1 to 3)(i + 1) = -40 report "u(1 to 3)(i+1)" severity failure;
        assert u.all(i to 3)(i) = -30 report "u.all(i to 3)(i)" severity failure;
        u(i to 3)(3) := 99;
        assert u(3) = 99 report "u(i to 3)(3) := 99" severity failure;
        assert s(2 to 4)(3) = 'l' report "s(2 to 4)(3)" severity failure;
        assert s(2 to i + 2)(i + 1) = 'l' report "s(2 to i+2)(i+1)"
            severity failure;
        assert c(2 to 4)(3) = 'r' report "c(2 to 4)(3)" severity failure;
        assert c(2 to i + 2)(i + 1) = 'r' report "c(2 to i+2)(i+1)"
            severity failure;
        assert l(2 to 4)(3) = 'l' report "l(2 to 4)(3)" severity failure;
        assert l(2 to i + 2)(i + 1) = 'l' report "l(2 to i+2)(i+1)"
            severity failure;
        assert l.all(2 to 4)(3) = 'l' report "l.all(2 to 4)(3)"
            severity failure;
        report "A " & integer'image(u(1 to i)(i)) & " "
            & character'image(s(2 to i + 2)(i + 1)) & " "
            & character'image(l(2 to 4)(3));
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== m45_slice_bound_user_plus ====
-- IEEE 1076-2008 8.5, 12.3, 16.2.3: a slice bound computed by a user "+"
-- (declared beside its type, so it hides the predefined one) is that
-- function's value: v(lo to lo + 2) with this "+" adding one more is
-- v(3 to 6), of length 4, in 'LENGTH, 'IMAGE and an assignment, with a
-- literal or a variable operand. F-K-V100 re-measured (m45): not
-- reproduced. Vivado xsim 2025.2.1 passes every check.
-- (With a user "+"(idx, integer) visible beside the predefined one,
-- lo + 2 is ambiguous (9.3.6: the context determines no unique target type
-- for the literal's implicit conversion; 12.5), which fsim reports
-- (FSIM-VHDL-TYPE-002) and xsim accepts.)
package m45_slice_bound_user_plus_p is
  type idx is range 0 to 15;
  type arr is array (idx range <>) of bit;
  function "+"(a, b : idx) return idx;
end package;
package body m45_slice_bound_user_plus_p is
  function "+"(a, b : idx) return idx is
  begin
    return idx(integer(a) + integer(b) + 1);
  end function;
end package body;
use work.m45_slice_bound_user_plus_p.all;
entity m45_slice_bound_user_plus is end entity;
architecture t of m45_slice_bound_user_plus is
begin
  process
    variable v : arr(0 to 15) := (others => '1');
    variable lo : idx := 3;
    variable two : idx := 2;
    variable s : arr(0 to 3);
  begin
    assert v(lo to lo + 2)'length = 4 report "FAIL: literal 'length" severity failure;
    assert v(lo to lo + two)'length = 4 report "FAIL: variable 'length" severity failure;
    assert integer'image(v(lo to lo + 2)'length) = "4" report "FAIL: 'image" severity failure;
    s := v(lo to lo + 2);
    assert s = "1111" report "FAIL: assignment" severity failure;
    assert idx'image(lo + 2) = "6" report "FAIL: bound" severity failure;
    report "PASS";
    wait;
  end process;
end architecture t;


-- ==== vhdl_slice_element_index_20261126 ====
-- IEEE 1076-2008 8.4, 8.5: an indexed name whose prefix is a slice of an
-- element of an array of arrays (`v3(1)(1 to 1)(1)`) denotes an element of
-- that element: the slice's index range is a subrange of the element's, so
-- the index selects within the element, as a target and as a value, with
-- constant and run-time indices. An element of a BIT_VECTOR element of a
-- record an access value designates (`q.a(i)`, 8.3) is one BIT.
-- Expected values verified on Vivado xsim 2025.2.1.
entity vhdl_slice_element_index_20261126 is
end entity;

architecture sim of vhdl_slice_element_index_20261126 is
  subtype idx is integer range 1 to 10;
  type aray1 is array (idx) of bit;
  type aray2 is array (idx range <>) of aray1;
  type rec is record
    a : bit_vector(3 downto 0);
    n : integer;
  end record;
  type prec is access rec;
begin
  p : process is
    variable v3 : aray2(1 to 2);
    variable v4 : aray2(1 to 2) := ("1000000000", "0010000000");
    variable v2 : aray1;
    variable q : prec := new rec'(a => "0000", n => 5);
    variable i : integer := 1;
    variable j : integer := 3;
  begin
    -- Targets (tc1119 of the VESTS suite, 6.5).
    v3(1)(1 to 1)(1) := '1';
    v3(1)(2 to 3)(3) := '1';
    v3(2)(i to j)(j) := '1';
    assert v3(1) = "1010000000" and v3(2) = "0010000000"
      report "slice element targets wrote " & to_string(v3(1)) & " "
        & to_string(v3(2))
      severity failure;
    -- Values.
    v2(1) := v4(1)(1 to 1)(1);
    v2(2) := v4(2)(2 to 3)(3);
    v2(3) := v4(i)(1 to 2)(i);
    v2(4) := v4(2)(i to j)(j);
    assert v2 = "1111000000"
      report "slice element values read " & to_string(v2)
      severity failure;
    -- An element of a STD.STANDARD vector element of a designated record.
    q.a(i) := '1';
    q.a(j) := '1';
    assert q.a = "1010" and q.n = 5
      report "q.a(i) wrote " & to_string(q.a)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_standard_enumeration_views_of_formals ====
-- A view (an alias with a subtype indication, IEEE 1076-2008 6.6.2) of an
-- inout formal or a constant indexed by a STD.STANDARD enumeration type
-- (CHARACTER, SEVERITY_LEVEL) names elements by position, in either
-- direction (8.4). A SEVERITY_LEVEL value known only at run time indexes an
-- inout formal (8.4). The bound of an array indexed by a subtype of BIT is
-- a BIT (16.2.3), and the image of a non-graphic CHARACTER bound is its
-- name (5.7, 16.2.2).
entity bf_vhdl_standard_enumeration_views_of_formals is end;
architecture sim of bf_vhdl_standard_enumeration_views_of_formals is
  type charr is array (character range <>) of integer;
  type sevarr is array (severity_level range <>) of integer;
  subtype sbit is bit;
  type sbarr is array (sbit range <>) of integer;

  constant co : charr('b' to 'd') := (10, 20, 30);
  alias cv : charr('d' downto 'b') is co;

  procedure on_character(w : inout charr; got : out integer) is
    alias aw : charr('c' downto 'b') is w;
  begin
    got := aw('c') * 10 + aw'length;
    aw('b') := 5;
  end;

  procedure on_severity(w : inout sevarr; s : severity_level; got : out integer) is
    alias aw : sevarr(warning to failure) is w;
  begin
    got := aw(s);
    aw(s) := 0;
  end;

  function bounds(w : sbarr) return bit_vector is
  begin
    return w'left & w'right;
  end;

  function high_image(lo : character) return string is
    variable w : charr(lo to character'val(128));
  begin
    return character'image(w'right) & character'image(w'left);
  end;
begin
  process
    variable c : charr('x' to 'y') := (7, 8);
    variable sv : sevarr(note to error) := (1, 2, 3);
    variable sb : sbarr('0' to '1');
    variable got : integer;
  begin
    assert cv('b') = 30 and cv('d') = 10 report "constant view " & integer'image(cv('b'))
      severity failure;
    on_character(c, got);
    assert got = 72 and c = (7, 5) report "on_character " & integer'image(got) severity failure;
    on_severity(sv, failure, got);
    assert got = 3 and sv = (1, 2, 0) report "on_severity " & integer'image(got) severity failure;
    assert bounds(sb) = "01" and bounds(sb)'length = 2
      report "bounds length " & integer'image(bounds(sb)'length) severity failure;
    assert high_image(nul) = "c128nul" report "high_image " & high_image(nul) severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== bf_vhdl_standard_literal_homographs ====
-- An enumeration type may declare literals that also exist in package STANDARD. Both are visible
-- (IEEE 1076-2008 12.4: each overloads the other), and the context decides between them (12.5).
entity bf_vhdl_standard_literal_homographs is
end entity;
architecture test of bf_vhdl_standard_literal_homographs is
  type control is (idle, stx, soh, etx);
  type outcome is (good, error, failure);
  constant frame : string(1 to 2) := (stx, etx);
  constant joined : string := "a" & stx & soh;
  signal filled : string(1 to 2) := (others => etx);

  function code(c : character) return integer is
  begin
    return character'pos(c);
  end function;
  function code(c : control) return integer is
  begin
    return 100 + control'pos(c);
  end function;
  function only_character(c : character) return integer is
  begin
    return character'pos(c);
  end function;
begin
  process
    variable c : character;
    variable state : control;
    variable text : string(1 to 2);
    variable result : outcome;
    variable level : severity_level;
  begin
    assert frame(1) = character'val(2) and frame(2) = character'val(3)
      report "a constant's aggregate" severity error;
    assert joined(2) = character'val(2) and joined(3) = character'val(1)
      report "a concatenation" severity error;
    assert filled(2) = character'val(3) report "a signal's aggregate" severity error;
    text := (stx, etx);
    assert text = frame report "an assigned aggregate" severity error;
    text := stx & soh;
    assert text = joined(2 to 3) report "an assigned concatenation" severity error;
    text(1) := etx;
    c := stx;
    state := stx;
    assert character'pos(text(1)) = 3 and character'pos(c) = 2 report "a character" severity error;
    assert control'pos(state) = 1 report "a control" severity error;
    assert c = stx and state = stx report "both types compared" severity error;
    assert only_character(soh) = 1 report "an actual" severity error;
    assert code(control'(soh)) = 102 and code(character'(soh)) = 1 report "qualified" severity error;
    case c is
      when soh => report "wrong choice" severity error;
      when stx => null;
      when others => report "no choice" severity error;
    end case;
    case state is
      when stx => null;
      when others => report "no choice of control" severity error;
    end case;
    result := error;
    level := error;
    assert outcome'pos(result) = 1 and severity_level'pos(level) = 2 report "levels" severity failure;
    level := failure;
    assert severity_level'pos(level) = 3 and level /= error report "failure" severity failure;
    report "a message of STANDARD's level" severity note;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_standard_vector_subtype_bounds ====
-- A subtype declared without a constraint of an unconstrained STD.STANDARD
-- array (BIT_VECTOR, BOOLEAN_VECTOR, INTEGER_VECTOR, REAL_VECTOR,
-- TIME_VECTOR) is unconstrained too (IEEE 1076-2008 5.3.2.2, 6.3): a formal
-- of that subtype takes its actual's index range (4.2.2.1, 6.5.6.2) and a
-- function result has the bounds of the value returned. A mark of such a
-- subtype, or of a subtype of one, was taken as constrained with no
-- constraint: bounds from the index subtype (0 to 7 for 1 to 8).
package bf_vhdl_standard_vector_subtype_bounds_pkg is
  subtype bits is bit_vector;
  subtype bits2 is bits;
  subtype bools is boolean_vector;
  subtype ints is integer_vector;
  subtype reals is real_vector;
  subtype times is time_vector;
end package;

use work.bf_vhdl_standard_vector_subtype_bounds_pkg.all;

entity bf_vhdl_standard_vector_subtype_bounds is
end entity;

architecture sim of bf_vhdl_standard_vector_subtype_bounds is
  subtype local_bits is bit_vector;

  function id(s : bits) return bits is
  begin
    return s;
  end function;

  function id2(s : bits2) return bits2 is
  begin
    return s;
  end function;

  function idl(s : local_bits) return local_bits is
  begin
    return s;
  end function;

  function left_of(s : bits) return integer is
  begin
    return s'left;
  end function;

  function idb(s : bools) return bools is
  begin
    return s;
  end function;

  function idi(s : ints) return ints is
  begin
    return s;
  end function;

  function idr(s : reals) return reals is
  begin
    return s;
  end function;

  function idt(s : times) return times is
  begin
    return s;
  end function;
begin
  process
    variable errors : natural := 0;
    variable v8 : bits(1 to 8) := "10110100";
    variable d8 : bits(8 downto 1) := "10110100";

    procedure check(what : string; got, want : integer) is
    begin
      if got /= want then
        report what & ": got " & integer'image(got) & ", expected "
          & integer'image(want) severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure check(what : string; got, want : bit_vector) is
    begin
      if got /= want then
        report what & ": got " & to_string(got) & ", expected "
          & to_string(want) severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure slice_of(f : bits; want : bit_vector) is
    begin
      check("formal left", f'left, 1);
      check("formal right", f'right, 8);
      check("formal slice", f(2 to 4), want);
    end procedure;

    constant r : bits := id(v8);
    constant rd : bits := id(d8);
    constant b : bools := idb((true, false, true));
    constant i : ints := idi((10 => 3, 11 => 4));
    constant re : reals := idr((5 => 1.0, 6 => 2.0));
    constant t : times := idt((2 => 1 ns, 3 => 2 ns));
  begin
    check("result left", r'left, 1);
    check("result right", r'right, 8);
    check("result slice", r(2 to 4), "011");
    check("descending result left", rd'left, 8);
    check("descending result slice", rd(7 downto 5), "011");
    check("call left", id(v8)'left, 1);
    check("chained subtype left", id2(v8)'left, 1);
    check("chained subtype slice", id2(v8)(2 to 4), "011");
    check("call slice", id(v8)(2 to 4), "011");
    check("local subtype left", idl(v8)'left, 1);
    check("formal left in callee", left_of(v8), 1);
    check("formal left of a slice", left_of(v8(3 to 5)), 3);
    slice_of(id(v8), "011");
    slice_of(v8, "011");
    check("boolean_vector left", b'left, 0);
    check("boolean_vector length", b'length, 3);
    check("integer_vector left", i'left, 10);
    check("integer_vector element", i(11), 4);
    check("real_vector left", re'left, 5);
    check("time_vector left", t'left, 2);
    check("time_vector element", t(3) / 1 ns, 2);
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== d8_standard_edge_with_ieee ====
-- IEEE 1076-2008 16.3, 12.5: RISING_EDGE and FALLING_EDGE of BIT and BOOLEAN
-- are declared in STANDARD; with IEEE.STD_LOGIC_1164 also visible, the call
-- on a BIT or BOOLEAN signal is decided by overload resolution and denotes
-- the STANDARD function, not the STD_ULOGIC one.
library ieee;
use ieee.std_logic_1164.all;

entity d8_standard_edge_with_ieee is
end entity;

architecture test of d8_standard_edge_with_ieee is
    signal sa : bit := '0';
    signal sb : boolean := true;
begin
    process
    begin
        sa <= '1';
        sb <= false;
        wait for 0 ns;
        assert rising_edge(sa) severity failure;
        assert not falling_edge(sa) severity failure;
        assert falling_edge(sb) severity failure;
        assert not rising_edge(sb) severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== m42_standard_enumeration_subtype_default ====
-- IEEE 1076-2008 6.4.2.3: a scalar object without an initial value starts
-- at T'LEFT of its subtype. A subtype of a STD.STANDARD enumeration type
-- with a range constraint (`bit range '1' to '1'`, `boolean range true to
-- true`, `severity_level range error to failure`, 16.3) starts at the left
-- bound of that range, for variables of processes, functions and
-- procedures and for record elements and array elements of such subtypes.
-- Values verified on Vivado xsim 2025.2.1.
entity m42_standard_enumeration_subtype_default is
end entity;

architecture test of m42_standard_enumeration_subtype_default is
    subtype one is bit range '1' to '1';
    subtype tt is boolean range true to true;
    subtype severe is severity_level range error to failure;
    subtype down_bit is bit range '1' downto '0';
    type rec is record
        f : one;
        g : tt;
        h : severe;
    end record;
    type one_array is array (0 to 1) of one;
    function defaults return string is
        variable fb : one;
        variable fg : tt;
        variable fs : severe;
        variable fr : rec;
    begin
        return bit'image(fb) & boolean'image(fg) & severity_level'image(fs)
            & bit'image(fr.f) & boolean'image(fr.g) & severity_level'image(fr.h);
    end function;
    procedure check_procedure is
        variable pb : one;
        variable pg : tt;
    begin
        assert pb = '1' and pg report "procedure" severity failure;
    end procedure;
begin
    process
        variable vb : one;
        variable vg : tt;
        variable vs : severe;
        variable vd : down_bit;
        variable plain : bit;
        variable plain_boolean : boolean;
        variable vr : rec;
        variable va : one_array;
    begin
        assert vb = '1' report "vb" severity failure;
        assert vg report "vg" severity failure;
        assert vs = error report "vs" severity failure;
        assert vd = '1' report "vd" severity failure;
        assert plain = '0' and not plain_boolean report "plain" severity failure;
        assert vr.f = '1' and vr.g and vr.h = error report "vr" severity failure;
        assert va(0) = '1' and va(1) = '1' report "va" severity failure;
        assert defaults = "'1'trueerror'1'trueerror" report "function" severity failure;
        check_procedure;
        report "D " & bit'image(vb) & boolean'image(vg) & severity_level'image(vs)
            & bit'image(vd) & " " & defaults;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== m45_standard_array_conversion_shaped ====
-- IEEE 1076-2008 9.3.6: a type conversion between closely related array
-- types; to an unconstrained target the result has the operand's bounds.
-- Here the targets are the STD.STANDARD types BIT_VECTOR and STRING (16.3)
-- and the operands are objects whose length is known only when the
-- subprogram runs; the STRING result has the operand's bounds; and a slice
-- of a STRING formal converts to another array of CHARACTER. F-K-V180: fsim read `bit_vector(u)` as a call naming no
-- visible function (FSIM-ELAB-VHNAME-001) because analysis stores a
-- STANDARD type mark as its STANDARD row, not as a declaration. The lengths
-- come from a signal, so no tool folds them. Confirmed on Vivado xsim
-- 2025.2.1.
entity m45_standard_array_conversion_shaped is
end entity;
architecture a of m45_standard_array_conversion_shaped is
  type bits is array (natural range <>) of bit;
  type chars is array (positive range <>) of character;
  signal four : integer := 0;
  function to_bv(x : integer) return bit_vector is
    variable u : bits(0 to x - 1) := (others => '0');
  begin
    u(0) := '1';
    u(x - 1) := '1';
    return bit_vector(u);
  end function;
  procedure to_text(x : integer; r : out string) is
    variable c : chars(1 to x) := (others => 'a');
  begin
    c(x) := 'z';
    r := string(c);
  end procedure;
  function text_of(x : integer) return string is
    variable c : chars(x to x + 3) := (others => 'q');
  begin
    c(x + 3) := 'z';
    return string(c);
  end function;
  function last_of(x : integer; t : string) return character is
    variable c : chars(1 to x);
  begin
    c := chars(t(2 to x + 1));
    return c(x);
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : bit_vector(3 downto 0);
    variable s : string(1 to 4);
    variable ok : boolean := true;
  begin
    wait for 2 ns;
    v := to_bv(four);
    if v /= "1001" then
      report "bit_vector conversion " & to_string(v) severity error;
      ok := false;
    end if;
    to_text(four, s);
    if s /= "aaaz" then
      report "string conversion " & s severity error;
      ok := false;
    end if;
    if text_of(four) /= "qqqz" or text_of(four)'left /= 4
      or text_of(four)'right /= 7 then
      report "string conversion result " & text_of(four) & " "
        & integer'image(text_of(four)'left) & " to "
        & integer'image(text_of(four)'right) severity error;
      ok := false;
    end if;
    if last_of(3, "pqrs") /= 's' then
      report "character array conversion of a STRING slice" severity error;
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


-- ==== m45_standard_array_subtype_conversion ====
-- IEEE 1076-2008 9.3.6: a one-dimensional declared array converts to a
-- constrained subtype of a STD.STANDARD array type (16.3) whose element
-- type is its own, and back; the result has the subtype's bounds.
-- F-K-V180: fsim reported such a conversion "not closely related"
-- (FSIM-ELAB-VHCONV-003) because the STANDARD type has no array
-- declaration to compare with. Confirmed on Vivado xsim 2025.2.1.
entity m45_standard_array_subtype_conversion is
end entity;
architecture a of m45_standard_array_subtype_conversion is
  type bits is array (natural range <>) of bit;
  type ints is array (natural range <>) of integer;
  type bools is array (natural range <>) of boolean;
  subtype b4 is bit_vector(1 to 4);
  subtype iv2 is integer_vector(1 to 2);
  subtype bv2 is boolean_vector(0 to 1);
begin
  p : process
    variable u : bits(7 downto 4) := "1001";
    variable i : ints(5 to 6) := (7, 9);
    variable b : bools(3 to 4) := (true, false);
    variable v : bit_vector(1 to 4);
    variable vi : integer_vector(1 to 2);
    variable vb : boolean_vector(0 to 1);
    variable back : ints(0 to 1);
    variable ok : boolean := true;
  begin
    v := b4(u);
    vi := iv2(i);
    vb := bv2(b);
    back := ints(vi);
    if v /= "1001" then
      report "BIT_VECTOR subtype " & to_string(v) severity error;
      ok := false;
    end if;
    if vi(1) /= 7 or vi(2) /= 9 or back(1) /= 9 then
      report "INTEGER_VECTOR subtype" severity error;
      ok := false;
    end if;
    if not vb(0) or vb(1) then
      report "BOOLEAN_VECTOR subtype" severity error;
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


-- ==== vhdl_standard_enumeration_range_left_20261127 ====
-- IEEE 1076-2008 6.4.2.3, 5.2.2.1, 16.3: the implicit default value of a
-- signal of a scalar subtype T is T'LEFT, so a subtype of BIT or BOOLEAN
-- with a range constraint starts at the left bound of that range, also as
-- a record or array element (these used to start at '0' and FALSE, the
-- type's own leftmost values). Vivado xsim 2025.2.1 passes every check.
entity vhdl_standard_enumeration_range_left_20261127 is
end entity;

architecture sim of vhdl_standard_enumeration_range_left_20261127 is
  subtype one is bit range '1' to '1';
  subtype yes is boolean range true to true;
  type rec is record
    f : one;
    g : yes;
  end record;
  type one_array is array (0 to 1) of one;
  signal b : one;
  signal o : boolean range true to true;
  signal y : yes;
  signal r : rec;
  signal a : one_array;
  signal c : character range 'a' to 'z';
begin
  process
  begin
    assert b = '1' report "FAIL: b" severity failure;
    assert o report "FAIL: o" severity failure;
    assert y report "FAIL: y" severity failure;
    assert r.f = '1' and r.g report "FAIL: record elements" severity failure;
    assert a(0) = '1' and a(1) = '1' report "FAIL: array elements" severity failure;
    assert c = 'a' report "FAIL: c" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_standard_named_user_types ====
-- IEEE 1076-2008 12.3, 6.4.2.3, 16.3: a type a design declares with the
-- simple name of a STD.STANDARD type (NATURAL, REAL, CHARACTER, TIME) is
-- that design type wherever a name denotes it, never the predefined one: a
-- record element of it starts at its own leftmost value (6.4.2.3), and a
-- constant or generic of it holds its own values. A signal, a record element
-- and an array element of the design NATURAL or REAL start at that type's
-- leftmost value, not at the predefined type's, and the image of a value
-- of the design REAL or TIME (integer types, 5.2.3) is an integer literal
-- (16.2.2), not a floating or physical one.
-- Verified on Vivado xsim 2025.2.1: every check passes.
package vhdl_standard_named_user_types_pkg is
    type natural is range 5 to 10;
    type real is range 20 to 30;
    type character is (cx, cy, cz);
    type time is range 0 to 100;
    type rec is record
        a : natural;
        b : real;
        c : character;
        d : time;
    end record;
    type natural_array is array (0 to 1) of natural;
    type real_array is array (0 to 1) of real;
end package;

use work.vhdl_standard_named_user_types_pkg;

entity vhdl_standard_named_user_types is
    generic (
        g : vhdl_standard_named_user_types_pkg.real := 25;
        gc : vhdl_standard_named_user_types_pkg.character
            := vhdl_standard_named_user_types_pkg.cy;
        gt : vhdl_standard_named_user_types_pkg.time := 7
    );
end entity;

architecture t of vhdl_standard_named_user_types is
    signal r : vhdl_standard_named_user_types_pkg.rec;
    signal n : vhdl_standard_named_user_types_pkg.natural;
    signal s : vhdl_standard_named_user_types_pkg.real;
    signal na : vhdl_standard_named_user_types_pkg.natural_array;
    signal ra : vhdl_standard_named_user_types_pkg.real_array;
    constant kr : vhdl_standard_named_user_types_pkg.real := 21;
    constant kc : vhdl_standard_named_user_types_pkg.character
        := vhdl_standard_named_user_types_pkg.cz;
begin
    process
    begin
        assert vhdl_standard_named_user_types_pkg.natural'pos(r.a) = 5
            report "record element of the design NATURAL did not start at 5"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'pos(r.b) = 20
            report "record element of the design REAL did not start at 20"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.character'pos(r.c) = 0
            severity failure;
        assert vhdl_standard_named_user_types_pkg.time'pos(r.d) = 0
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'pos(g) = 25
            severity failure;
        assert vhdl_standard_named_user_types_pkg.character'pos(gc) = 1
            severity failure;
        assert vhdl_standard_named_user_types_pkg.time'pos(gt) = 7
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'pos(kr) = 21
            severity failure;
        assert vhdl_standard_named_user_types_pkg.character'pos(kc) = 2
            severity failure;
        assert vhdl_standard_named_user_types_pkg.natural'pos(n) = 5
            report "signal of the design NATURAL did not start at 5"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'pos(s) = 20
            report "signal of the design REAL did not start at 20"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.natural'pos(na(1)) = 5
            report "array element of the design NATURAL did not start at 5"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'pos(ra(0)) = 20
            report "array element of the design REAL did not start at 20"
            severity failure;
        assert vhdl_standard_named_user_types_pkg.real'image(kr) = "21"
            report "image of the design REAL" severity failure;
        assert vhdl_standard_named_user_types_pkg.time'image(gt) = "7"
            report "image of the design TIME" severity failure;
        assert vhdl_standard_named_user_types_pkg.time'image(r.d) = "0"
            report "image of a record element of the design TIME"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== bf_vhdl_two_state_copy_unwritten_formals ====
-- IEEE 1076-2008 4.2.2.1, 4.2.2.2: an inout formal not assigned on the
-- path a call takes gives its actual back the value it passed, 'U' and
-- 'X' included; an out formal not assigned gives its subtype's default
-- ('U', 4.2.2.2 NOTE 2; xsim agrees, nvc keeps the actual's value).
-- Procedures with a constant argument run as specialized copies
-- whose formals no operation reads (audit r27 G1/G2: the copies' fast
-- code dropped those values' unknown marks, giving '1' or "00001000").
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_two_state_copy_unwritten_formals is
end entity;

architecture sim of bf_vhdl_two_state_copy_unwritten_formals is
  procedure sp(k : in integer; n : in integer; v : inout std_logic; acc : inout integer) is
  begin
    for i in 1 to n loop
      acc := acc + i;
    end loop;
    if k > 5 then
      v := '1';
    end if;
  end procedure;

  procedure untouched(k : in integer; n : in integer; v : inout std_logic; acc : inout integer) is
  begin
    for i in 1 to n loop
      acc := acc + i;
    end loop;
    if k > 5 then
      acc := acc + 1;
    end if;
  end procedure;

  procedure always(k : in integer; n : in integer; v : inout std_logic; acc : inout integer) is
  begin
    for i in 1 to n loop
      acc := acc + i;
    end loop;
    if k > 5 then
      v := '1';
    else
      v := '0';
    end if;
  end procedure;

  procedure po(k, n : in integer; v : out std_logic; acc : inout integer) is
  begin
    for i in 1 to n loop
      acc := acc + i;
    end loop;
    if k > 5 then
      v := '1';
    end if;
  end procedure;

  procedure pv(k, n : in integer; v : inout std_logic_vector(7 downto 0); acc : inout integer) is
  begin
    for i in 1 to n loop
      acc := acc + i;
    end loop;
    if k > 5 then
      v := "00001000";
    end if;
  end procedure;

  signal r : std_logic;
  signal clk : std_logic := '0';
begin
  r <= '0';
  r <= clk; -- 'X' once clk is '1'

  process
    variable v, x : std_logic;
    variable v8 : std_logic_vector(7 downto 0);
    variable acc, k : integer := 0;
    variable ok : boolean := true;
    procedure expect(tag : string; got, want : std_logic) is
    begin
      report tag & " " & std_logic'image(got);
      if got /= want then
        report tag & ": got " & std_logic'image(got) & ", expected " & std_logic'image(want)
          severity error;
        ok := false;
      end if;
    end procedure;
  begin
    clk <= '1';
    wait for 1 ns;
    x := r;
    k := 1;
    for round in 1 to 3 loop
      v := '0'; sp(k, 4, v, acc); expect("sp 0", v, '0');
      v := x; sp(k, 4, v, acc); expect("sp X", v, 'X');
      v := 'U'; sp(k, 4, v, acc); expect("sp U literal", v, 'U');
      v := 'X'; sp(k, 4, v, acc); expect("sp X literal", v, 'X');
      v := 'U'; sp(k + 8, 4, v, acc); expect("sp assigned", v, '1');
      v := 'U'; untouched(k, 4, v, acc); expect("untouched U literal", v, 'U');
      v := x; untouched(k, 4, v, acc); expect("untouched X", v, 'X');
      v := 'U'; always(k, 4, v, acc); expect("always", v, '0');
      v := x; always(k + 8, 4, v, acc); expect("always assigned", v, '1');
      v := '1'; po(k, 4, v, acc); expect("out unassigned", v, 'U');
      v := '0'; po(k + 8, 4, v, acc); expect("out assigned", v, '1');
      v8 := "0000X000"; pv(k, 4, v8, acc);
      report "pv " & to_string(v8);
      if v8 /= "0000X000" then
        report "pv: got " & to_string(v8) & ", expected 0000X000" severity error;
        ok := false;
      end if;
    end loop;
    report "acc " & integer'image(acc);
    if acc /= 360 then
      report "acc: got " & integer'image(acc) & ", expected 360" severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
