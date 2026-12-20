-- fsim: top=bf_vhdl_alias_view_bound_elaborated_once(sim) top=bf_vhdl_alias_view_bounds_once(sim) top=bf_vhdl_alias_view_enumeration_function_bounds(sim) top=bf_vhdl_alias_view_formal_element_static(sim) top=bf_vhdl_alias_view_inout_elaborated_bounds(sim) top=bf_vhdl_alias_view_late_index_types(sim) top=bf_vhdl_alias_view_range_attribute_slice(sim) top=d8_alias_implicit_operation(test) top=d8_alias_of_alias_signature(test) top=d8_alias_signal_actual(test) top=d8_alias_type_context_reference(a) top=e3_alias_signature(test) top=e3_alias_signature_operator(test) top=e3_alias_signature_standard(test) top=vhdl_alias_object_subtype_attribute(sim) top=vhdl_alias_of_alias_index(sim) top=vhdl_alias_package_object_index(test) top=vhdl_alias_package_signal(sim) top=vhdl_alias_part_attributes(t) top=vhdl_alias_part_names(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_alias_view_bound_elaborated_once ====
--
-- The subtype indication of an alias declaration is elaborated once, when
-- the alias is (IEEE 1076-2008 14.4.2.6, 14.4.2.1): an impure function in a
-- bound of its index range is called once per elaboration, also when the
-- alias's length must be checked against its object's (6.6.2 c) 2)) (audit
-- r44 F2: the check evaluated the bounds a second time).
-- 14.4.2.6: the check is of "the subtype associated with the alias" the
-- elaboration of its subtype indication established. nvc 1.16 evaluates
-- the bound a second time for the check ("first call: 2 bound
-- evaluations"); Vivado xsim 2025.2.1 stops with SIGSEGV.
entity bf_vhdl_alias_view_bound_elaborated_once is
end entity;

architecture sim of bf_vhdl_alias_view_bound_elaborated_once is
begin
  process
    variable calls : integer := 0;
    impure function nxt return integer is
    begin
      calls := calls + 1;
      return 0;
    end function;
    procedure view(v : string; c : out character) is
      alias a : string(nxt + 1 to v'length) is v;
    begin
      c := a(a'left);
    end procedure;
    variable s : string(1 to 8) := "abcdefgh";
    variable c : character;
  begin
    view(s, c);
    assert calls = 1 report "first call: " & integer'image(calls) & " bound evaluations"
      severity failure;
    assert c = 'a' report "first call: element" severity failure;
    view(s(3 to 5), c);
    assert calls = 2 report "second call: " & integer'image(calls) & " bound evaluations"
      severity failure;
    assert c = 'c' report "second call: element" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_alias_view_bounds_once ====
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


-- ==== bf_vhdl_alias_view_enumeration_function_bounds ====
-- A view with bounds known only when it is elaborated, of an array whose
-- index type is an enumeration type, names elements by position (IEEE
-- 1076-2008 6.6.2, 8.4): in a function (a constant-class formal) too, its
-- own bounds as indexes, its attributes of the index type (16.2.3).
entity bf_vhdl_alias_view_enumeration_function_bounds is end;
architecture sim of bf_vhdl_alias_view_enumeration_function_bounds is
  type st is (s0, s1, s2, s3, s4, s5);
  type starr is array (st range <>) of integer;

  function in_function(w : starr; hi : st) return integer is
    alias aw : starr(hi downto st'pred(st'pred(hi))) is w;
  begin
    return aw(st'pred(hi)) * 100 + aw(aw'right);
  end;

  procedure own_bounds(w : inout starr; lo : in st) is
    alias aw : starr(lo to st'succ(st'succ(lo))) is w;
  begin
    assert aw'left = lo and aw'high = st'succ(st'succ(lo)) and aw'length = 3
      report "own_bounds attributes" severity failure;
    aw(aw'right) := 72;
    aw(aw'low) := 70;
  end;
begin
  process
    variable a : starr(s3 downto s1) := (10, 11, 12);
    variable b : starr(s1 to s3) := (10, 11, 12);
  begin
    assert in_function(a, s5) = 1112 and in_function(b, s4) = 1112
      report "in_function " & integer'image(in_function(a, s5)) & " "
        & integer'image(in_function(b, s4)) severity failure;
    own_bounds(b, s2);
    assert b = (70, 11, 72) report "own_bounds write" severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== bf_vhdl_alias_view_formal_element_static ====
--
-- An element of an alias that views a formal with its own index range is a
-- static name (IEEE 1076-2008 6.6.2 c), 8.1, 9.4.3 k): `n(0)` of `alias n :
-- std_logic_vector(7 downto 0) is v` may be aliased, and denotes the element
-- of V at the same position from the left (6.6.2, 8.4). The formal's
-- direction is known only at the call, so the element's index in V reads
-- V'ASCENDING (audit r44 F1: reported FSIM-ELAB-VHALIAS-005).
-- nvc 1.16 and Vivado xsim 2025.2.1 accept it and print the PASS report.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_alias_view_formal_element_static is
end entity;

architecture sim of bf_vhdl_alias_view_formal_element_static is
  function last(v : std_logic_vector) return std_logic is
    alias n : std_logic_vector(7 downto 0) is v;
    alias x : std_logic is n(0);
  begin
    return x;
  end function;
  function first(v : std_logic_vector) return std_logic is
    alias n : std_logic_vector(0 to 7) is v;
    alias x : std_logic is n(0);
  begin
    return x;
  end function;
begin
  process
    variable d : std_logic_vector(15 downto 8) := "10000001";
    variable a : std_logic_vector(1 to 8) := "01111110";
  begin
    d(8) := '0';
    assert last(d) = '0' report "descending actual: last element" severity failure;
    assert first(d) = '1' report "descending actual: first element" severity failure;
    a(8) := '1';
    assert last(a) = '1' report "ascending actual: last element" severity failure;
    assert first(a) = '0' report "ascending actual: first element" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_alias_view_inout_elaborated_bounds ====
--
-- An alias with a subtype indication views its object with its own index
-- range: the element at index I is the object's element at the same
-- position from the left (IEEE 1076-2008 6.6.2, 8.4), also when no bound
-- of the view is known before the alias is elaborated (`w'length downto
-- vn`, `vn + 7 downto vn`) and the object is an inout formal (audit r44 F3:
-- AW(I) read and wrote W(I), AW(AW'LEFT) was outside W's range).
-- nvc 1.16 prints the PASS report; Vivado xsim 2025.2.1 stops with SIGSEGV.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_alias_view_inout_elaborated_bounds is
end entity;

architecture sim of bf_vhdl_alias_view_inout_elaborated_bounds is
  procedure down(w : inout std_logic_vector; r : out std_logic_vector(1 to 4)) is
    variable vn : integer := 1;
    alias aw : std_logic_vector(w'length + vn - 1 downto vn) is w;
  begin
    r := aw(aw'left) & aw(1) & aw(2) & aw(aw'right);
    aw(1) := 'Z';
  end procedure;
  procedure down2(w : inout std_logic_vector; r : out std_logic_vector(1 to 2)) is
    variable vn : integer := 1;
    alias aw : std_logic_vector(vn + 7 downto vn) is w;
  begin
    r := aw(8) & aw(2);
    aw(8) := 'H';
  end procedure;
  procedure up(w : inout std_logic_vector; r : out std_logic_vector(1 to 2)) is
    variable vn : integer := 1;
    alias aw : std_logic_vector(vn to vn + 7) is w;
  begin
    r := aw(1) & aw(2);
    aw(2) := 'L';
  end procedure;
begin
  process
    variable w : std_logic_vector(7 downto 0) := x"A6";
    variable r4 : std_logic_vector(1 to 4);
    variable r2 : std_logic_vector(1 to 2);
  begin
    -- w = 1010_0110: aw(8) = w(7), aw(1) = w(0), aw(2) = w(1), aw'right = aw(1).
    down(w, r4);
    assert r4 = "1010" report "down read " & to_string(r4) severity failure;
    assert w = "1010011Z" report "down write " & to_string(w) severity failure;
    w := x"A6";
    down2(w, r2);
    assert r2 = "11" report "down2 read " & to_string(r2) severity failure;
    assert w = "H0100110" report "down2 write " & to_string(w) severity failure;
    w := x"A6";
    -- ascending view: aw(1) = w(7), aw(2) = w(6).
    up(w, r2);
    assert r2 = "10" report "up read " & to_string(r2) severity failure;
    assert w = "1L100110" report "up write " & to_string(w) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_alias_view_late_index_types ====
-- An alias view whose bounds are known only when it is elaborated names
-- elements by position in the object (IEEE 1076-2008 6.6.2, 8.4): for an
-- index type that is a user integer type, an integer subtype or an
-- enumeration type too; its index in an element alias is the written one
-- (6.6.2 c)), and a loop over its 'RANGE walks its own bounds (16.2.3).
entity bf_vhdl_alias_view_late_index_types is end;
architecture sim of bf_vhdl_alias_view_late_index_types is
  type color is (red, green, blue, black, white);
  type carr is array (color range <>) of integer;
  type idx is range 0 to 63;
  type uarr is array (idx range <>) of integer;
  subtype small is integer range 0 to 63;
  type sarr is array (small range <>) of integer;
  type iarr is array (integer range <>) of integer;

  -- A bound from a constant of the subprogram; the element alias's index
  -- is written (static).
  procedure by_length(w : inout iarr) is
    constant len : natural := w'length;
    alias xv : iarr(len - 1 downto 0) is w;
    alias lsb : integer is xv(0);
  begin
    assert lsb = 13 report "by_length read " & integer'image(lsb) severity failure;
    lsb := 91;
  end;

  procedure by_formal(w : inout iarr; vn : in integer) is
    alias aw : iarr(vn + 3 downto vn) is w;
    alias e : integer is aw(5);
  begin
    assert e = 10 report "by_formal read " & integer'image(e) severity failure;
    e := 92;
  end;

  procedure walk(w : inout iarr; vn : in integer; order : out integer; back : out integer) is
    alias aw : iarr(vn to vn + w'length - 1) is w;
  begin
    order := 0;
    for k in aw'range loop
      aw(k) := k;
      order := order * 10 + (k - vn);
    end loop;
    back := 0;
    for k in aw'reverse_range loop
      back := back * 10 + (k - vn);
    end loop;
    aw(vn) := 55;
  end;

  procedure on_subtype(w : inout sarr; vn : in small) is
    alias aw : sarr(vn + 3 downto vn) is w;
  begin
    assert aw(0) = 13 and aw(3) = 10 and aw(1) = 12
      report "on_subtype read " & integer'image(aw(0)) & integer'image(aw(3))
      severity failure;
    aw(0) := 98;
  end;

  procedure on_type(w : inout uarr; vn : in idx) is
    alias aw : uarr(vn to vn + 3) is w;
  begin
    assert aw(vn) = 10 and aw(vn + 2) = 12
      report "on_type read " & integer'image(aw(vn)) severity failure;
    aw(vn + 3) := 97;
  end;

  procedure on_enumeration(w : inout carr; lo : in color) is
    alias aw : carr(lo to color'succ(color'succ(lo))) is w;
  begin
    assert aw(lo) = 10 and aw(color'succ(lo)) = 11
      report "on_enumeration read " & integer'image(aw(lo))
        & integer'image(aw(color'succ(lo))) severity failure;
    aw(color'succ(lo)) := 92;
  end;

  procedure on_enumeration_down(w : inout carr; hi : in color) is
    alias aw : carr(hi downto color'pred(color'pred(hi))) is w;
  begin
    assert aw(hi) = 10 and aw(color'pred(hi)) = 11
      report "on_enumeration_down read " & integer'image(aw(hi)) severity failure;
    assert aw'left = hi and aw'right = color'pred(color'pred(hi)) and aw'length = 3
      and aw'low = color'pred(color'pred(hi)) and aw'high = hi and not aw'ascending
      report "on_enumeration_down bounds " & color'image(aw'left) & " "
        & color'image(aw'right) & integer'image(aw'length) severity failure;
    aw(color'pred(color'pred(hi))) := 93;
  end;
begin
  process
    variable u : iarr(0 to 3) := (10, 11, 12, 13);
    variable order, back : integer;
    variable s : sarr(0 to 3) := (10, 11, 12, 13);
    variable t : uarr(4 to 7) := (10, 11, 12, 13);
    variable c : carr(red to blue) := (10, 11, 12);
  begin
    by_length(u);
    assert u = (10, 11, 12, 91) report "by_length write" severity failure;
    u := (10, 11, 12, 13);
    by_formal(u, 2);
    assert u = (92, 11, 12, 13) report "by_formal write" severity failure;
    walk(u, 2, order, back);
    assert u = (55, 3, 4, 5) report "walk write" severity failure;
    assert order = 123 and back = 3210
      report "walk order " & integer'image(order) & " " & integer'image(back)
      severity failure;
    on_subtype(s, 0);
    assert s = (10, 11, 12, 98) report "on_subtype write" severity failure;
    on_type(t, 20);
    assert t = (10, 11, 12, 97) report "on_type write" severity failure;
    on_enumeration(c, green);
    assert c = (10, 92, 12) report "on_enumeration write" severity failure;
    c := (10, 11, 12);
    on_enumeration_down(c, white);
    assert c = (10, 11, 93) report "on_enumeration_down write" severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== bf_vhdl_alias_view_range_attribute_slice ====
-- A slice of an alias declared with a subtype indication by a range
-- attribute (8.5) selects the elements of the alias's view (6.6.2): the
-- range attribute is a discrete range, not an index.
entity bf_vhdl_alias_view_range_attribute_slice is
end entity;

architecture sim of bf_vhdl_alias_view_range_attribute_slice is
begin
  process
    constant r24 : string(2 to 4) := "XYZ";
    constant r42 : bit_vector(4 downto 2) := "000";
    variable vv : string(1 to 8) := "abcdefgh";
    variable ww : string(11 to 18) := "abcdefgh";
    variable bv : bit_vector(1 to 8) := "10110100";
    variable bd : bit_vector(7 downto 0) := "10110100";
    alias af : string(1 to 8) is vv;
    alias aw : string(1 to 8) is ww;
    alias ab : bit_vector(1 to 8) is bv;
    alias ad : bit_vector(8 downto 1) is bd;
    variable ok : boolean := true;
    procedure check(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got " & got & " want " & want severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check("string view", af(r24'range), "bcd");
    check("offset view", aw(r24'range), "bcd");
    check("offset view left", integer'image(aw(r24'range)'left), "2");
    check("whole view range", af(af'range), "abcdefgh");
    check("bit view", to_string(ab(r24'range)), "011");
    check("bit downto view", to_string(ad(r42'range)), "010");
    check("bit downto view left", integer'image(ad(r42'range)'left), "4");
    check("bit downto view reverse", to_string(ad(r24'reverse_range)), "010");
    af(r24'range) := "PQR";
    check("string target", vv, "aPQRefgh");
    aw(r24'range) := "pqr";
    check("offset target", ww, "apqrefgh");
    ab(r24'range) := "100";
    check("bit target", to_string(bv), "11000100");
    ad(r42'range) := "111";
    check("bit downto target", to_string(bd), "10111110");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== d8_alias_implicit_operation ====
-- IEEE 1076-2008 6.6.3: a subprogram alias with a signature denotes the
-- implicitly declared operation (5.2.6, 5.3.2.4) or STANDARD function whose
-- parameter and result type profile the signature matches.
entity d8_alias_implicit_operation is
end entity;

architecture test of d8_alias_implicit_operation is
    type color is (red, green);
    alias img is to_string [bit return string];
    alias cimg is to_string [color return string];
    alias bvimg is to_string [bit_vector return string];
begin
    process
        variable v : bit_vector(1 downto 0) := "10";
    begin
        assert img('1') = "1" severity failure;
        assert cimg(green) = "green" severity failure;
        assert bvimg(v) = "10" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_alias_of_alias_signature ====
-- IEEE 1076-2008 6.6.3: an alias of a subprogram name denotes the
-- subprogram its signature selects. TO_HEX_STRING is itself a set of aliases
-- (STD_LOGIC_1164, NUMERIC_STD), so the signature of the local alias must
-- select through every alias on the way, and the call h(foo) must resolve.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity d8_alias_of_alias_signature is
end entity;

architecture test of d8_alias_of_alias_signature is
    subtype sv is std_ulogic_vector;
    signal foo : std_ulogic_vector(7 downto 0) := x"ab";
begin
    process
        alias h is to_hex_string [sv return string];
    begin
        assert h(foo) = "AB" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_alias_signal_actual ====
-- IEEE 1076-2019 6.6.1, 6.6.2: an object alias of a signal denotes that
-- signal, so it is a signal name: it may be the actual of the signal formal
-- of RISING_EDGE (16.8).
library ieee;
use ieee.std_logic_1164.all;

entity d8_alias_signal_actual is
end entity;

architecture test of d8_alias_signal_actual is
  signal aclk : std_logic := '0';
  alias clk is aclk;
  signal edges : natural := 0;
begin
  process (clk)
  begin
    if rising_edge(clk) then
      edges <= edges + 1;
    end if;
  end process;

  process
  begin
    aclk <= '1';
    wait for 1 ns;
    assert clk = '1' severity failure;
    assert edges = 1 severity failure;
    aclk <= '0';
    wait for 1 ns;
    assert clk = '0' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_alias_type_context_reference ====
-- IEEE 1076-2019 6.3, 6.6.2, 13.4: a package subtype and a type alias of
-- STD_ULOGIC_VECTOR, visible to the package only through a context
-- reference, denote that type; a signal of them in a unit that also sees
-- IEEE only through the context reference has its layout.
library ieee;
context ieee.ieee_std_context;
package d8_atcr_types is
  alias logic_vec is std_ulogic_vector;
  subtype logic_byte is std_ulogic_vector(7 downto 0);
end package;

library ieee;
context ieee.ieee_std_context;
use work.d8_atcr_types.all;
entity d8_alias_type_context_reference is
end entity;

architecture a of d8_alias_type_context_reference is
  signal foo : logic_vec (7 downto 0) := (others => '0');
  signal bar : logic_byte := (others => '0');
begin
  foo <= x"ab" after 10 ns;
  bar <= x"5c" after 10 ns;
  process
  begin
    wait for 20 ns;
    assert foo = x"ab" severity failure;
    assert bar = x"5c" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e3_alias_signature ====
-- IEEE 1076-2019 6.6.3: the signature of a subprogram alias selects exactly
-- one subprogram of the overload set its name denotes, whether an explicit
-- overload or an implicitly declared operation (5.2.6, 9.2); each alias is
-- called through its own designator. (STANDARD operations: the
-- e3_alias_signature_operator and e3_alias_signature_standard fixtures.)
package e3_alias_signature_pkg is
    function pick(x : integer) return integer;
    function pick(x : boolean) return integer;
    function pick(x : bit) return integer;
end package;

package body e3_alias_signature_pkg is
    function pick(x : integer) return integer is
    begin
        return x + 100;
    end function;
    function pick(x : boolean) return integer is
    begin
        if x then return 1; else return 0; end if;
    end function;
    function pick(x : bit) return integer is
    begin
        if x = '1' then return 11; else return 10; end if;
    end function;
end package body;

use work.e3_alias_signature_pkg.all;
entity e3_alias_signature is
end entity;

architecture test of e3_alias_signature is
    type color is (red, green, blue);
    -- An explicit overload: only the boolean one.
    alias pick_bool is pick [boolean return integer];
    alias pick_bit is pick [bit return integer];
    -- Implicit operations of an enumeration type (5.2.6, 9.2).
    alias color_eq is "=" [color, color return boolean];
    alias color_img is to_string [color return string];
    alias color_max is maximum [color, color return color];
begin
    process
    begin
        assert pick_bool(true) = 1 severity failure;
        assert pick_bool(false) = 0 severity failure;
        assert pick_bit('1') = 11 severity failure;
        assert color_eq(red, red) severity failure;
        assert not color_eq(red, blue) severity failure;
        assert color_img(green) = "green" severity failure;
        assert color_max(red, blue) = blue severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e3_alias_signature_operator ====
-- IEEE 1076-2019 6.6.3: an alias designated by an operator symbol denotes the
-- one operation its signature selects: the STD.STANDARD "+" of INTEGER and of
-- REAL (16.3), an operation a type declaration implicitly declares (5.2.6,
-- 9.2) and an explicit overload; each is called as an operator.
package e3_alias_signature_operator_pkg is
    function "-"(l : integer; r : boolean) return integer;
    function "-"(l : integer; r : bit) return integer;
end package;

package body e3_alias_signature_operator_pkg is
    function "-"(l : integer; r : boolean) return integer is
    begin
        if r then return l - 1; else return l; end if;
    end function;
    function "-"(l : integer; r : bit) return integer is
    begin
        if r = '1' then return l - 10; else return l; end if;
    end function;
end package body;

entity e3_alias_signature_operator is
end entity;

architecture test of e3_alias_signature_operator is
    use work.e3_alias_signature_operator_pkg.all;
    type color is (red, green, blue);
    alias "+" is std.standard."+" [integer, integer return integer];
    alias "+" is std.standard."+" [real, real return real];
    -- COLOR's "=" is implicitly declared here (5.2.6), not in STD.STANDARD.
    alias "=" is "=" [color, color return boolean];
    alias "-" is work.e3_alias_signature_operator_pkg."-" [integer, boolean return integer];
begin
    process
    begin
        assert 2 + 3 = 5 severity failure;
        assert 1.5 + 2.0 = 3.5 severity failure;
        assert red = red severity failure;
        assert not (red = blue) severity failure;
        assert 5 - true = 4 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e3_alias_signature_standard ====
-- IEEE 1076-2019 6.6.3, 16.3: an alias designated by an identifier whose
-- name is an operator symbol denotes the STD.STANDARD operation its
-- signature selects (here the "+" of INTEGER and of REAL, and the "<" of
-- TIME), although other "+" overloads are visible; each alias is called
-- through its own designator.
package e3_alias_signature_standard_pkg is
    function "+"(l : integer; r : boolean) return integer;
end package;

package body e3_alias_signature_standard_pkg is
    function "+"(l : integer; r : boolean) return integer is
    begin
        if r then return l + 1; else return l; end if;
    end function;
end package body;

use work.e3_alias_signature_standard_pkg.all;
entity e3_alias_signature_standard is
end entity;

architecture test of e3_alias_signature_standard is
    alias plus_int is "+" [integer, integer return integer];
    alias plus_real is "+" [real, real return real];
    alias plus_bool is "+" [integer, boolean return integer];
    alias time_less is "<" [time, time return boolean];
begin
    process
    begin
        assert plus_int(2, 3) = 5 severity failure;
        assert plus_real(1.5, 2.0) = 3.5 severity failure;
        assert plus_bool(2, true) = 3 severity failure;
        assert time_less(1 ns, 2 ns) severity failure;
        assert not time_less(2 ns, 1 ns) severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_alias_object_subtype_attribute ====
-- IEEE 1076-2008 6.6.2: an object alias declared without a subtype
-- indication has the subtype of the object its name denotes; 16.2.2: A'SUBTYPE
-- of such an alias is that subtype (here also through an alias of an alias
-- and an alias of a record element). Expected values from the LRM; not
-- verified on another simulator.
entity vhdl_alias_object_subtype_attribute is
end entity;

architecture sim of vhdl_alias_object_subtype_attribute is
  type pair is record
    small : integer range 2 to 5;
    word  : bit_vector(7 downto 4);
  end record;
begin
  process
    variable v : integer range 0 to 9 := 3;
    alias sa is v;
    alias sb is sa;
    variable w : sa'subtype := 7;
    variable x : sb'subtype := 8;
    variable p : pair := (small => 4, word => "1010");
    alias ps is p.small;
    alias pw is p.word;
    variable y : ps'subtype := 5;
    variable z : pw'subtype := "0110";
    subtype sa_t is sa'subtype;
    subtype sb_t is sb'subtype;
    subtype ps_t is ps'subtype;
  begin
    assert w = 7 severity failure;
    assert x = 8 severity failure;
    assert sa_t'low = 0 and sa_t'high = 9 severity failure;
    assert sb_t'high = 9 severity failure;
    assert y = 5 and ps_t'low = 2 and ps_t'high = 5 severity failure;
    assert z = "0110" and z'left = 7 and z'right = 4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_alias_of_alias_index ====
-- IEEE 1076-2008 6.6.2: an object alias of an object alias denotes the object
-- the aliased alias denotes, so it is indexed, sliced, read, written and
-- given to attributes like the object. Expected values from the LRM; not
-- verified on another simulator.
entity vhdl_alias_of_alias_index is
end entity;

architecture sim of vhdl_alias_of_alias_index is
  signal s : bit_vector(3 downto 0) := "1010";
  alias sc is s;
  alias se is sc;
begin
  process
    variable v : integer_vector(1 to 3) := (10, 20, 30);
    alias c is v;
    alias e is c;
    alias f is e;
    variable str : string(1 to 4) := "wxyz";
    alias sa is str;
    alias sb is sa;
  begin
    assert e(2) = 20 severity failure;
    assert f(3) = 30 severity failure;
    assert e'length = 3 and e'left = 1 and f'high = 3 severity failure;
    e(1) := 11;
    assert v(1) = 11 and c(1) = 11 severity failure;
    assert e(2 to 3) = (20, 30) severity failure;
    assert sb(3) = 'y' and sb'length = 4 severity failure;
    assert se(1) = '1' and se(0) = '0' and se'left = 3 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_alias_package_object_index ====
-- IEEE 1076-2008 6.6.2, 8.3, 12.3: an object alias of an expanded name of a
-- package signal (`alias a is pkg.s`) denotes that whole signal, so an
-- indexed name through the alias (8.4) writes the element of the package's
-- signal; an expanded name and an alias of a package signal denote the
-- package's object even where a declaration of the architecture with the
-- same simple name hides it from direct visibility. Expected values from the
-- LRM; also run on Vivado xsim 2025.2.1 (prints PASS).
package vhdl_alias_package_object_index_pkg is
    signal s : bit_vector(3 downto 0) := "0000";
    signal t : bit_vector(3 downto 0) := "0000";
    signal h : bit_vector(3 downto 0) := "0000";
end package;

use work.vhdl_alias_package_object_index_pkg;

entity vhdl_alias_package_object_index is
end entity;

architecture test of vhdl_alias_package_object_index is
    -- A homograph of the package's h (12.3: it hides only direct visibility).
    signal h : bit_vector(3 downto 0) := "1111";
    alias at is vhdl_alias_package_object_index_pkg.t;
    alias ah is work.vhdl_alias_package_object_index_pkg.h;
begin
    at(2) <= '1';
    ah <= "0101";
    process
        alias a is vhdl_alias_package_object_index_pkg.s;
    begin
        a(1) <= '1';
        wait for 1 ns;
        assert vhdl_alias_package_object_index_pkg.s = "0010" severity failure;
        assert a = "0010" severity failure;
        assert vhdl_alias_package_object_index_pkg.t = "0100" severity failure;
        assert at(2) = '1' severity failure;
        assert work.vhdl_alias_package_object_index_pkg.h = "0101" severity failure;
        assert ah = "0101" severity failure;
        assert h = "1111" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_alias_package_signal ====
-- IEEE 1076-2008 6.6.2, 4.7: an object alias of a package signal, or of a
-- whole-object alias of one declared in the package, denotes that signal,
-- and an alias of an alias of a part of it denotes that part, with the
-- subtype of the alias it names, wherever it is declared (an architecture
-- or a process). Expected values from the LRM; not verified on a commercial
-- simulator.
package vhdl_alias_package_signal_pkg is
  signal s : bit_vector(7 downto 0) := x"5A";
  alias a1 is s;
  alias b4l : bit_vector(3 downto 0) is s(3 downto 0);
  -- a2(4 to 7) is s(3 downto 0), viewed as 3 downto 0.
  alias a2 : bit_vector(0 to 7) is s;
  alias b4r : bit_vector(3 downto 0) is a2(4 to 7);
end package;

use work.vhdl_alias_package_signal_pkg.all;
entity vhdl_alias_package_signal is
end entity;

architecture sim of vhdl_alias_package_signal is
  alias lo is s;
  alias l1 is a1;
  alias l4 is b4l;
  alias lr is b4r;
begin
  process
    alias pl is s;
    alias p4 is b4l;
  begin
    assert lo = x"5A" and l1 = x"5A" and pl = x"5A" severity failure;
    assert l4 = "1010" and p4 = "1010" and p4(1) = '1' severity failure;
    assert l4'left = 3 and l4'right = 0 and p4'length = 4 severity failure;
    assert lo(1) = '1' and l1(0) = '0' severity failure;
    -- An alias without a subtype indication has the subtype of the alias
    -- it names (6.6.2): lr'range is 3 downto 0, not a2's 4 to 7.
    assert lr = "1010" and lr'left = 3 and lr'right = 0 severity failure;
    assert lr(3) = '1' and lr(0) = '0' and lr'length = 4 severity failure;
    lo <= x"F0";
    wait for 1 ns;
    assert s = x"F0" and l1 = x"F0" and pl(7) = '1' severity failure;
    assert l4 = "0000" and p4 = "0000" and lr = "0000" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_alias_part_attributes_20261125 ====
-- IEEE 1076-2008 16.2.3, 6.6.1 c) and d), 6.6.2: the attributes of an alias of
-- a part of an object (a slice) are those of the aliased part, as for the
-- object a slice names: A'LEFT, 'RIGHT, 'HIGH, 'LOW, 'LENGTH, 'ASCENDING, 'RANGE.
-- Verified on Vivado xsim 2025.2.1.
entity vhdl_alias_part_attributes is end;
architecture t of vhdl_alias_part_attributes is
  signal sig : bit_vector(3 downto 0) := "0110";
  type rv is array (0 to 3) of real;
  signal rs : rv := (1.0, 2.0, 3.0, 4.0);
  alias a is sig(2 downto 1);
  alias ra is rs(1 to 2);
  signal fail : boolean := false;
begin
  process
    variable n : integer := 0;
  begin
    assert a'left = 2 report "left" severity failure;
    assert a'right = 1 report "right" severity failure;
    assert a'high = 2 report "high" severity failure;
    assert a'low = 1 report "low" severity failure;
    assert a'length = 2 report "length" severity failure;
    assert a'ascending = false report "asc" severity failure;
    for i in a'range loop n := n + i; end loop;
    assert n = 3 report "range" severity failure;
    assert ra'left = 1 report "rleft" severity failure;
    assert ra'length = 2 report "rlength" severity failure;
    assert ra(1) = 2.0 report "ra1" severity failure;
    assert a'subtype'left = 2 report "subtype left" severity failure;
    assert integer'image(a'left) = "2" report "image" severity failure;
    report "PASS"; wait;
  end process;
end;


-- ==== vhdl_alias_part_names ====
-- IEEE 1076-2008 6.6.2, 8.3, 8.4, 8.5: an object alias of an element or a
-- slice of an object denotes that part of the object, so an indexed name, a
-- slice name or a selected name whose prefix is the alias (or an alias of
-- the alias) denotes the corresponding part of the aliased name, for reads
-- and for writes, of signals and variables, also for an alias declared in a
-- package. An alias with a subtype indication views the part with its own
-- index range (positional correspondence). An alias of a package denotes
-- the package and no object (6.6.3). Expected values from the LRM. Vivado xsim 2025.2.1
-- fails two checks against 6.6.2: it writes `rr.g` into recs(1).f(0)
-- (recs(1).f = "1001", recs(1).g = '0') and drops the write through VB, an
-- alias of an alias of a variable slice (v = "0010"); every other check
-- passes there.
package vhdl_alias_part_names_pkg is
    signal ps : bit_vector(7 downto 0) := (others => '0');
    alias pa is ps(5 downto 2);
    constant pc : integer := 11;
end package;

use work.vhdl_alias_part_names_pkg;

entity vhdl_alias_part_names is
end entity;

architecture test of vhdl_alias_part_names is
    type rec is record
        f : bit_vector(3 downto 0);
        g : bit;
    end record;
    type recs_t is array (0 to 2) of rec;
    signal sig : bit_vector(3 downto 0) := "0000";
    signal r : rec := (f => "0000", g => '0');
    signal recs : recs_t := (others => (f => "0000", g => '0'));
    signal a2 : bit_vector(1 to 10) := "0000100000";
    alias a is sig(2 downto 1);
    alias lo is a;
    alias rf is r.f;
    alias rr is recs(1);
    alias b4l : bit_vector(1 to 4) is a2(5 to 8);
    alias pk is work.vhdl_alias_part_names_pkg;
begin
    a(1) <= '1';
    rf(2) <= '1';
    rr.f(3) <= '1';
    rr.g <= '1';
    vhdl_alias_part_names_pkg.pa(3) <= '1';
    process
        variable v : bit_vector(3 downto 0) := "0000";
        alias va is v(3 downto 1);
        alias vb is va(2 downto 2);
    begin
        va(1) := '1';
        vb(2) := '1';
        lo(2) <= '1';
        b4l <= "0110";
        wait for 1 ns;
        assert sig = "0110" severity failure;
        assert a = "11" and a(2) = '1' and a(2 downto 1) = "11" severity failure;
        assert lo(1) = '1' severity failure;
        assert r.f = "0100" and rf(2) = '1' severity failure;
        assert recs(1).f = "1000" and recs(1).g = '1' and rr.g = '1' severity failure;
        assert recs(0).f = "0000" and recs(2).g = '0' severity failure;
        assert v = "0110" and va(2) = '1' and vb(2) = '1' severity failure;
        assert vhdl_alias_part_names_pkg.ps = "00001000" severity failure;
        assert vhdl_alias_part_names_pkg.pa(3) = '1' severity failure;
        assert a2 = "0000011000" severity failure;
        assert b4l(2) = '1' and b4l(1) = '0' severity failure;
        assert b4l'left = 1 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
