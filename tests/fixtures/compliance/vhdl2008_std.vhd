-- fsim: top=bf_vhdl_two_state_unknown_arguments(sim) top=be_r5_vhdl_static_element_assignment(a) top=bf_vhdl_static_input_actuals top=bf_vhdl_static_length_logical_runtime_slice_value(sim) top=bf_vhdl_static_slice_of_call_result_range(sim) top=vhdl_static_call_array_ordering(a) top=bf_vhdl_std_logic_logical_runtime_slice_bounds(sim) top=bf_vhdl_std_ulogic_constant_ordering_minmax(sim) top=bf_vhdl_std_ulogic_generic_bound_position(sim) top=bf_vhdl_std_ulogic_generic_bound_signal(sim) top=bf_vhdl_std_ulogic_generic_bound_two_levels(sim) top=bf_vhdl_std_ulogic_literal_default_and_subrange(sim) top=bf_vhdl_std_ulogic_predefined_ordering(sim) top=bf_vhdl_std_ulogic_string_ordering_forms(sim) top=vhdl_std_input_host_standard_input_20261127(test) top=vhdl_std_logic_port_driver_initial_20261127(sim) top=bf_vhdl_string_attribute_range_actual(sim) top=bf_vhdl_string_constant_copy_range(sim) top=bf_vhdl_string_constant_initializer_range(sim) top=bf_vhdl_string_extremum_bounds std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_two_state_unknown_arguments ====
-- IEEE 1076-2008 4.2.2.2, 14.6: every call passes its actual's value,
-- 'U' and 'X' included. Small functions and procedures are first called
-- many times with known arguments, then with 'U' and 'X' ones: each such
-- call must see the unknown value (audit r26 F1: after known calls, a
-- 'U' or 'X' argument was read as '0' or '1'). An inout formal written
-- on one path only keeps its unknown value on the other, through a shared
-- program and through a copy specialized on a constant argument.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_two_state_unknown_arguments is
end entity;

architecture sim of bf_vhdl_two_state_unknown_arguments is
  function pick(a : std_logic; n : integer) return integer is
  begin
    if a = '1' then
      return n + 1;
    else
      return n - 1;
    end if;
  end function;

  function mux(s : std_logic; a, b : integer) return integer is
  begin
    case s is
      when '0' => return a;
      when '1' => return b;
      when others => return -1;
    end case;
  end function;

  function toi(a : unsigned(7 downto 0)) return integer is
  begin
    return to_integer(a) + 1;
  end function;

  function fib(n : integer; s : std_logic) return integer is
  begin
    if n < 2 then
      if s = '1' then
        return 1;
      else
        return 0;
      end if;
    end if;
    return fib(n - 1, s) + fib(n - 2, s);
  end function;

  procedure set_if(x : inout std_logic; c : boolean; k : integer; n : inout integer) is
  begin
    if c then
      x := '1';
    end if;
    n := n + k;
  end procedure;

  signal r : std_logic;
  signal clk : std_logic := '0';
begin
  r <= '0';
  r <= clk; -- 'X' once clk is '1'

  process
    variable acc, n : integer := 0;
    variable u : std_logic;
    variable one : std_logic := '1';
    variable xv : std_logic;
    variable k8 : unsigned(7 downto 0) := x"05";
    variable u8 : unsigned(7 downto 0);
    variable ok : boolean := true;
    procedure expect(tag : string; got, want : integer) is
    begin
      report tag & " " & integer'image(got);
      if got /= want then
        report tag & ": got " & integer'image(got) & ", expected " & integer'image(want)
          severity error;
        ok := false;
      end if;
    end procedure;
    procedure expect_sl(tag : string; got, want : std_logic) is
    begin
      report tag & " " & std_logic'image(got);
      if got /= want then
        report tag & ": got " & std_logic'image(got) & ", expected " & std_logic'image(want)
          severity error;
        ok := false;
      end if;
    end procedure;
  begin
    for i in 1 to 20000 loop
      acc := pick(one, acc) + mux(one, 0, 1) + toi(k8) - 7;
      xv := '0';
      set_if(xv, i mod 2 = 0, 1, n);
      set_if(xv, true, 2, n);
    end loop;
    acc := acc + fib(12, one);
    expect("warm", acc, 20233);
    clk <= '1';
    wait for 1 ns;
    expect("pick U", pick(u, 10), 9);
    expect("pick X", pick(r, 10), 9);
    expect("pick 1", pick(one, 10), 11);
    expect("mux U", mux(u, 0, 1), -1);
    expect("mux X", mux(r, 0, 1), -1);
    expect("mux 1", mux(one, 0, 1), 1);
    expect("toi U", toi(u8), 1);
    expect("toi 5", toi(k8), 6);
    expect("fib U", fib(10, u), 0);
    expect("fib 1", fib(10, one), 89);
    xv := 'X';
    set_if(xv, false, 1, n);
    expect_sl("set_if X shared", xv, 'X');
    xv := 'U';
    set_if(xv, n < 0, 2, n);
    expect_sl("set_if U shared", xv, 'U');
    xv := r;
    set_if(xv, false, 2, n);
    expect_sl("set_if X copy", xv, 'X');
    expect("n", n, 60005);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_static_element_assignment ====
-- IEEE 1076-2019 11.8, 9.4.3, 10.6.2.1: a generate condition evaluates a
-- constant whose function assigns single elements of a local vector
-- (`r(11) := '0'`), a STD_LOGIC_VECTOR and a BIT_VECTOR (gate BE R5,
-- next-gate-found entry 85). Vivado xsim 2025.2.1 prints PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_static_element_assignment is end entity;
architecture a of be_r5_vhdl_static_element_assignment is
  function pack_cells(n : natural) return std_logic_vector is
    variable r : std_logic_vector(11 downto 0) := (others => '1');
  begin
    r(11 downto 9) := "011";
    r(11) := '0';
    r(n) := '0';
    return r;
  end function;
  function pb(n : natural) return bit_vector is
    variable r : bit_vector(3 downto 0) := (others => '1');
  begin
    r(n) := '0';
    return r;
  end function;
  constant k : std_logic_vector(11 downto 0) := pack_cells(3);
  constant kb : bit_vector(3 downto 0) := pb(2);
begin
  g : if k(11) = '0' and k(3) = '0' and k(4) = '1' and kb = "1011" generate
    process
    begin
      report "PASS";
      wait;
    end process;
  end generate;
end architecture;


-- ==== bf_vhdl_static_input_actuals ====
-- An input port associated with a globally static expression has the expression's value from the
-- start, without an event (IEEE 1076-2008 6.5.6.3, 9.4.3).
package bf_vhdl_static_input_actuals_pkg is
  type rec is record
    a : integer;
    b : bit_vector(1 to 3);
  end record;
  type numbers is array (0 to 3) of integer;
  function bits(n : natural) return bit_vector;
  function sum(n : natural) return integer;
  function make(n : natural) return rec;
  function many(n : natural) return numbers;
end package;

package body bf_vhdl_static_input_actuals_pkg is
  function bits(n : natural) return bit_vector is
    variable result : bit_vector(n + 2 downto n) := "110";
  begin
    return result;
  end function;

  function sum(n : natural) return integer is
    variable result : integer := 0;
  begin
    for i in 1 to n loop
      result := result + i;
    end loop;
    return result;
  end function;

  function make(n : natural) return rec is
  begin
    return (a => sum(n), b => bits(n));
  end function;

  function many(n : natural) return numbers is
    variable result : numbers;
  begin
    for i in numbers'range loop
      result(i) := n + i;
    end loop;
    return result;
  end function;
end package body;

use work.bf_vhdl_static_input_actuals_pkg.all;

entity bf_vhdl_static_input_actuals_leaf is
  generic (v0 : bit_vector(1 to 3); i0, a0, m0 : integer; w0 : bit_vector(99 downto 0);
    x0 : real; t0 : time; s0 : string);
  port (v : in bit_vector(1 to 3); i : in integer; r : in rec; m : in numbers;
    w : in bit_vector(99 downto 0); x : in real; t : in time; s : in string(1 to 3));
end entity;

architecture test of bf_vhdl_static_input_actuals_leaf is
begin
  process
  begin
    assert v = v0 and i = i0 and r.a = a0 and r.b = "110" and m(3) = m0 and w = w0 and x = x0
      and t = t0 and s = s0
      report "initial values of " & integer'image(i0) severity failure;
    wait on v, i, r, m, w, x, t, s for 1 ns;
    assert now = 1 ns report "event of " & integer'image(i0) severity failure;
    wait;
  end process;
end architecture;

use work.bf_vhdl_static_input_actuals_pkg.all;

entity bf_vhdl_static_input_actuals is
end entity;

architecture test of bf_vhdl_static_input_actuals is
  constant wide : bit_vector(99 downto 0) := (99 => '1', 0 => '1', others => '0');
  constant record_value : rec := make(3);
  constant list : numbers := many(7);
  constant letters : string := "ab";
begin
  direct : entity work.bf_vhdl_static_input_actuals_leaf
    generic map ("110", 10, 3, 8, wide, 2.5, 3 ns, "xyz")
    port map (bits(2), sum(4), make(2), many(5), wide, 2.5, 3 ns, "xyz");

  computed : entity work.bf_vhdl_static_input_actuals_leaf
    generic map ("010", 11, 6, 10, not wide, 5.0, 6 ns, "abc")
    port map (bits(2) and "011", sum(4) + 1, record_value, list, not wide, 2.5 * 2.0, 3 ns * 2,
      letters & 'c');

  instances : for n in 1 to 3 generate
    each : entity work.bf_vhdl_static_input_actuals_leaf
      generic map (bits(2) xor bits(5), n, sum(n), n + 3, wide sll n, real(n), n * 1 ns, "xyz")
      port map (bits(2) xor bits(5), sum(n) - sum(n - 1), make(n), many(n), wide sll n,
        real(sum(n) - sum(n - 1)), n * 1 ns, "xyz");
  end generate;

  process
  begin
    wait for 2 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_static_length_logical_runtime_slice_value ====
-- A logical operator with one operand of static length and the other a slice
-- whose bounds only run time gives has that length (9.2.2): its value is an
-- operand of TO_STRING, of a concatenation and a case expression.
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_static_length_logical_runtime_slice_value is end;
architecture sim of bf_vhdl_static_length_logical_runtime_slice_value is
  constant c3 : bit_vector(1 to 3) := "101"; constant cl3 : std_logic_vector(1 to 3) := "10X";
begin
  process
    variable vb : bit_vector(1 to 8) := "10110100"; variable vl : std_logic_vector(1 to 8) := "UX01ZWLH";
    variable p : integer := 5; variable q : integer := 7;
  begin
    assert to_string("101" or vb(p to q)) = "111" report "to_string" severity failure;
    assert to_string(cl3 or vl(p to q)) = "1XX" report "to_string std_logic" severity failure;
    assert to_string((c3 or vb(p to q)) & '1') = "1111" report "concatenation" severity failure;
    case c3 or vb(p to q) is
      when "111" => null;
      when others => report "case" severity failure;
    end case;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_static_slice_of_call_result_range ====
--
-- A slice with static bounds of a function's result: the result has the
-- index range of the value its function returns (IEEE 1076-2008 4.2.1),
-- which only its evaluation gives; the slice's bounds lie in that range
-- (8.5), not in 0 to its length - 1.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_static_slice_of_call_result_range is
end entity;

architecture sim of bf_vhdl_static_slice_of_call_result_range is
  function mkb(l, r : integer) return bit_vector is
    variable a : bit_vector(l downto r) := (others => '1');
  begin
    a(r) := '0';
    return a;
  end function;

  function mku(l, r : integer) return bit_vector is
    variable a : bit_vector(l to r) := (others => '1');
  begin
    a(r) := '0';
    return a;
  end function;

  function idl(v : std_logic_vector) return std_logic_vector is
  begin
    return v;
  end function;

  function mki(l, r : integer) return integer_vector is
    variable a : integer_vector(l to r);
  begin
    for i in a'range loop
      a(i) := i * 10;
    end loop;
    return a;
  end function;

  function rb(v : bit_vector) return string is
  begin
    return integer'image(v'left) & "," & integer'image(v'right) & ":" & to_string(v);
  end function;

  function rl(v : std_logic_vector) return string is
  begin
    return integer'image(v'left) & "," & integer'image(v'right) & ":" & to_string(v);
  end function;

  function ri(v : integer_vector) return string is
  begin
    return integer'image(v'left) & "," & integer'image(v'right) & ":"
      & integer'image(v(v'left)) & "." & integer'image(v(v'right));
  end function;

  procedure check(tag, got, want : string; ok : inout boolean) is
  begin
    if got /= want then
      report tag & ": got " & got & ", want " & want severity error;
      ok := false;
    end if;
  end procedure;
begin
  process
    variable ok : boolean := true;
    variable vl : std_logic_vector(11 downto 8) := "10HZ";
    variable t3 : bit_vector(2 downto 0);
    variable u3 : bit_vector(0 to 2);
    variable tl : std_logic_vector(1 downto 0);
    variable i2 : integer_vector(1 to 2);
  begin
    check("mkb(7, 2)(5 downto 3)", rb(mkb(7, 2)(5 downto 3)), "5,3:111", ok);
    check("mkb(7, 2)(4 downto 2)", rb(mkb(7, 2)(4 downto 2)), "4,2:110", ok);
    check("mku(3, 9)(7 to 9)", rb(mku(3, 9)(7 to 9)), "7,9:110", ok);
    check("idl(vl)(10 downto 9)", rl(idl(vl)(10 downto 9)), "10,9:0H", ok);
    check("mki(4, 8)(5 to 6)", ri(mki(4, 8)(5 to 6)), "5,6:50.60", ok);
    t3 := mkb(7, 2)(4 downto 2);
    check("t3", to_string(t3), "110", ok);
    u3 := mku(3, 9)(7 to 9);
    check("u3", to_string(u3), "110", ok);
    tl := idl(vl)(9 downto 8);
    check("tl", to_string(tl), "HZ", ok);
    i2 := mki(4, 8)(7 to 8);
    check("i2", integer'image(i2(1)) & "." & integer'image(i2(2)), "70.80", ok);
    if mkb(7, 2)(3 downto 2) /= "10" then
      report "mkb(7, 2)(3 downto 2) /= 10" severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_static_call_array_ordering ====
-- IEEE 1076-2008 9.2.3, 14.4.2.1: a pure function called with static array
-- actuals may be evaluated when the design is elaborated, and the value must
-- be the one the call computes when it runs. Its formals keep the array
-- values of their actuals: "01" < "10" is TRUE (lexicographic, '0' < '1' at
-- the leftmost element), whatever integer the bits would spell, and the body
-- with or without a report statement returns the same value.
entity vhdl_static_call_array_ordering is
end entity;

architecture a of vhdl_static_call_array_ordering is
  function blt(l, r : bit_vector) return boolean is
  begin
    return l < r;
  end function;
  function bge(l, r : bit_vector) return boolean is
  begin
    return l >= r;
  end function;
  function beq(l, r : bit_vector) return boolean is
  begin
    return l = r;
  end function;
  function ilt(l, r : integer_vector) return boolean is
  begin
    return l < r;
  end function;

  constant c_lt : boolean := blt("01", "10");
begin
  process
    variable x : bit_vector(1 to 2) := "01";
    variable y : bit_vector(1 to 2) := "10";
    variable b : boolean;
  begin
    b := blt("01", "10");
    assert b severity failure;
    assert blt("01", "10") severity failure;
    assert not blt("10", "01") severity failure;
    assert blt("011", "100") severity failure;
    assert not blt("100", "011") severity failure;
    assert blt(x, y) and not blt(y, x) severity failure;
    assert c_lt severity failure;
    assert bge("10", "01") and not bge("01", "10") severity failure;
    -- Different lengths are never equal, even when the bits spell the same
    -- number.
    assert not beq("01", "001") and beq("01", "01") severity failure;
    assert ilt((1, -2), (1, 0)) and not ilt((1, 0), (1, -2))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_std_logic_logical_runtime_slice_bounds ====
-- The STD_LOGIC_1164 logical functions of STD_ULOGIC_VECTOR return
-- 1 to L'LENGTH (16.7) also for operands sliced with run-time bounds;
-- the predefined BIT_VECTOR operators keep the left operand's range (9.2.2).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_logic_logical_runtime_slice_bounds is
end entity;

architecture sim of bf_vhdl_std_logic_logical_runtime_slice_bounds is
  function lft(v : std_logic_vector) return integer is
  begin
    return v'left;
  end function;
  function lfb(v : bit_vector) return integer is
  begin
    return v'left;
  end function;
begin
  process
    variable sv : std_logic_vector(1 to 8) := "10111010";
    variable bv : bit_vector(1 to 8) := "10111010";
    variable p : integer := 5;
    variable q : integer := 7;
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check(lft(not sv(p to q)) = 1, "not left");
    check(lft(sv(p to q) and sv(1 to 3)) = 1, "and left");
    check((not sv(p to q)) = "010", "not value");
    check(lfb(not bv(p to q)) = 5, "bit not left");
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_std_ulogic_constant_ordering_minmax ====
-- STD_ULOGIC values order by position (U X 0 1 Z W L H -, 9.2.3): constant
-- STD_LOGIC_VECTOR operands, arrays of a user type of STD_ULOGIC elements,
-- and the predefined MAXIMUM and MINIMUM of STD_ULOGIC (5.2.6).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_std_ulogic_constant_ordering_minmax is
end entity;
architecture sim of bf_vhdl_std_ulogic_constant_ordering_minmax is
  type ul_array is array (natural range <>) of std_ulogic;
  constant av : std_logic_vector(3 downto 0) := "X01Z";
  constant aw : std_logic_vector(3 downto 0) := "X01W";
  constant ua : ul_array(0 to 2) := "Z1H";
  constant ub : ul_array(0 to 2) := "W1-";
  constant folded : boolean := av < aw;
begin
  process
    variable x, y : std_ulogic;
    variable failures : natural := 0;
    procedure check(ok : boolean; tag : string) is
    begin
      if not ok then
        report tag severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    wait for 1 ns;
    check(folded, "folded constant ordering");
    check(av < aw, "constant <");
    check(av < "X01W", "constant < literal");
    check(not (av >= aw), "constant >=");
    check(aw > av, "constant >");
    check(ua < ub, "user array <");
    x := 'U'; y := '1';
    check(maximum(x, y) = '1', "maximum U 1");
    check(minimum(x, y) = 'U', "minimum U 1");
    x := '-'; y := 'H';
    check(maximum(x, y) = '-', "maximum - H");
    check(minimum(x, y) = 'H', "minimum - H");
    x := 'Z'; y := 'W';
    check(maximum(x, y) = 'W', "maximum Z W");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_std_ulogic_generic_bound_position ====
-- A STD_ULOGIC subtype whose left bound is a generic or a constant of value
-- '0' or '1' starts at that value (IEEE 1076-2008 6.4.2.3, 16.7): the
-- bound is its position in STD_ULOGIC (2, 3), not a BIT value (0, 1).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_position is
  generic (g0 : std_ulogic := '0'; g1 : std_logic := '1');
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_position is
  constant k1 : std_ulogic := '1';
  subtype st is std_ulogic range g1 to '-';
  function f return string is
    variable v0 : std_ulogic range g0 to '-';
    variable v1 : std_ulogic range k1 to '-';
  begin
    return std_ulogic'image(v0) & std_ulogic'image(v1);
  end function;
begin
  process
    procedure np(a : out std_ulogic range g0 to 'H'; b : out std_logic range g1 to 'H') is
    begin
    end procedure;
    variable v0 : std_ulogic range g0 to '-';
    variable v1 : std_logic range g1 to '-';
    variable vk : std_ulogic range k1 to '-';
    variable vs : st;
    variable pa, pb : std_ulogic := 'U';
  begin
    assert v0 = '0' and v1 = '1' and vk = '1' and vs = '1'
      report "variables: " & std_ulogic'image(v0) & std_ulogic'image(v1)
        & std_ulogic'image(vk) & std_ulogic'image(vs) severity failure;
    assert f = "'0''1'" report "function locals: " & f severity failure;
    assert st'left = '1' and st'low = '1'
      report "st'left: " & std_ulogic'image(st'left) severity failure;
    np(pa, pb);
    assert pa = '0' and pb = '1'
      report "out formals: " & std_ulogic'image(pa) & std_ulogic'image(pb) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_std_ulogic_generic_bound_signal ====
-- A signal of a STD_ULOGIC subtype whose left bound is a generic or a
-- constant starts at that bound's value (IEEE 1076-2008 6.4.2.3, 14.7.3.1),
-- including '0' and '1', which are the positions 2 and 3 of STD_ULOGIC.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_signal_leaf is
  generic (g : std_ulogic);
  port (o : out std_ulogic);
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_signal_leaf is
  constant k : std_ulogic := g;
  signal s : std_ulogic range g to '-';
  signal t : std_ulogic range k to '-';
begin
  process
  begin
    assert s = t report "s /= t" severity failure;
    o <= s;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_signal is
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_signal is
  constant c1 : std_ulogic := '1';
  signal s0, s1, sh : std_ulogic;
  signal sk : std_ulogic range c1 to '-';
begin
  l0 : entity work.bf_vhdl_std_ulogic_generic_bound_signal_leaf generic map (g => '0') port map (o => s0);
  l1 : entity work.bf_vhdl_std_ulogic_generic_bound_signal_leaf generic map (g => '1') port map (o => s1);
  lh : entity work.bf_vhdl_std_ulogic_generic_bound_signal_leaf generic map (g => 'H') port map (o => sh);
  process
  begin
    wait for 1 ns;
    assert s0 = '0' and s1 = '1' and sh = 'H' and sk = '1'
      report "values: " & std_ulogic'image(s0) & std_ulogic'image(s1)
        & std_ulogic'image(sh) & std_ulogic'image(sk)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_std_ulogic_generic_bound_two_levels ====
-- A STD_ULOGIC generic passed down two levels of instances is static (IEEE
-- 1076-2008 9.4.2): an out formal ranged by it starts at its value (6.4.2.3,
-- 14.6 b) 5)), for every value.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_two_levels_leaf is
  generic (g : std_ulogic);
  port (o : out std_ulogic);
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_two_levels_leaf is
begin
  process
    procedure np(x : out std_ulogic range g to '-') is
    begin
    end procedure;
    variable v : std_ulogic := 'U';
  begin
    np(v);
    o <= v;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_two_levels_mid is
  generic (g : std_ulogic);
  port (o : out std_ulogic);
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_two_levels_mid is
begin
  leaf : entity work.bf_vhdl_std_ulogic_generic_bound_two_levels_leaf
    generic map (g => g) port map (o => o);
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_generic_bound_two_levels is
end entity;

architecture sim of bf_vhdl_std_ulogic_generic_bound_two_levels is
  signal s0, s1, sw : std_ulogic;
begin
  m0 : entity work.bf_vhdl_std_ulogic_generic_bound_two_levels_mid generic map (g => '0') port map (o => s0);
  m1 : entity work.bf_vhdl_std_ulogic_generic_bound_two_levels_mid generic map (g => '1') port map (o => s1);
  mw : entity work.bf_vhdl_std_ulogic_generic_bound_two_levels_mid generic map (g => 'W') port map (o => sw);
  process
  begin
    wait for 1 ns;
    assert s0 = '0' and s1 = '1' and sw = 'W'
      report "values: " & std_ulogic'image(s0) & std_ulogic'image(s1) & std_ulogic'image(sw)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_std_ulogic_literal_default_and_subrange ====
-- A character literal is a value of the enumeration type its context gives
-- it (IEEE 1076-2008 9.3.2): '1' is a legal default of a STD_ULOGIC formal
-- (6.5.2), and '0' to '1' is a range within `std_ulogic range 'X' to '1'`
-- (5.2.1), whose positions are 1 to 3 (16.7).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_ulogic_literal_default_and_subrange is
end entity;

architecture sim of bf_vhdl_std_ulogic_literal_default_and_subrange is
  subtype my01 is std_ulogic range 'X' to '1';
  subtype s2 is my01 range '0' to '1';
  subtype s3 is my01 range '1' downto 'X';
  function h(cin : std_ulogic := '1') return std_ulogic is
  begin
    return cin;
  end function;
  function h2(n : integer; cin : std_ulogic := 'Z') return std_ulogic is
  begin
    return cin;
  end function;
  procedure p(o : out std_ulogic; cin : in std_ulogic := 'L') is
  begin
    o := cin;
  end procedure;
begin
  process
    variable v : s2;
    variable u : s3;
    variable w : X01 range '1' to '1';
    variable r : std_ulogic;
  begin
    p(r);
    assert h = '1' and h2(1) = 'Z' and h('0') = '0' and r = 'L'
      report "defaults: " & std_ulogic'image(h) & std_ulogic'image(h2(1))
        & std_ulogic'image(r)
      severity failure;
    assert v = '0' and u = '1' and w = '1' and s2'low = '0' and s3'low = 'X'
      report "subranges: " & std_ulogic'image(v) & std_ulogic'image(u)
        & std_ulogic'image(w)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_std_ulogic_predefined_ordering ====
-- STD_ULOGIC values order by their positions (U X 0 1 Z W L H -, 16.7),
-- metavalues too, and so do arrays of them, element by element (9.2.3).
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_std_ulogic_predefined_ordering is end;
architecture sim of bf_vhdl_std_ulogic_predefined_ordering is
  signal s : std_logic := 'H';
begin
  process
    variable x : std_logic := 'X'; variable y : std_logic := '1'; variable z : std_ulogic := '-';
    variable a : std_logic_vector(1 to 3) := "0X1"; variable b : std_logic_vector(1 to 3) := "01Z";
    variable v : std_logic_vector(1 to 8) := "UX01ZWLH"; variable i : integer := 2; variable j : integer := 5;
  begin
    assert x < y report "X < 1" severity failure;
    assert not (y < x) report "not 1 < X" severity failure;
    assert x <= x report "X <= X" severity failure;
    assert y >= x report "1 >= X" severity failure;
    assert z > s report "- > H" severity failure;
    assert v(i) < v(j) report "elements" severity failure;
    assert not (v(j) <= v(i)) report "elements reversed" severity failure;
    assert a < b report "vectors" severity failure;
    assert b > a report "vectors reversed" severity failure;
    assert 'U' < x report "U < X" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_std_ulogic_string_ordering_forms ====
-- Orderings of constant STD_LOGIC_VECTOR operands in forms held as strings
-- (slices whose bounds only run time gives, concatenations, unequal
-- lengths) are lexicographic by element position (U X 0 1 Z W L H -,
-- 9.2.3); MAXIMUM and MINIMUM of one STD_LOGIC_VECTOR take its greatest
-- and least element by position (5.3.2.4).
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_std_ulogic_string_ordering_forms is
end entity;
architecture sim of bf_vhdl_std_ulogic_string_ordering_forms is
  function b(x : boolean) return string is
  begin
    if x then return "T"; else return "F"; end if;
  end function;
  function im(x : std_ulogic) return string is
  begin
    return std_ulogic'image(x)(2 to 2);
  end function;
  constant k4 : std_logic_vector(3 downto 0) := "0110";
  constant j4 : std_logic_vector(3 downto 0) := "0111";
  constant k5 : std_logic_vector(4 downto 0) := "00111";
  constant av : std_logic_vector(3 downto 0) := "X01Z";
  constant aw : std_logic_vector(3 downto 0) := "X01W";
  constant a3 : std_logic_vector(2 downto 0) := "X01";
  type ua is array (natural range <>) of std_ulogic;
  constant xa : ua(0 to 3) := "X01Z";
  constant xb : ua(0 to 3) := "X01W";
begin
  process
    variable p : integer := 1;
    variable vv : std_logic_vector(3 downto 0) := "X01Z";
    variable vw : std_logic_vector(2 downto 0) := "0Z1";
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
    check(b(k4(p downto 0) < "11") & b(k4(p downto 0) < j4) & b(k4 < j4(p downto 0))
      & b(('0' & k4) < k5) & b((k4 & '1') < k5), "TFTTF", "slices and concatenations");
    check(b((av & av) < (av & aw)) & b((av & "Z") < (av & "W")) & b((a3 & 'Z') < (a3 & 'W'))
      & b((av & aw) >= (av & av)) & b(('Z' & a3) < ('W' & a3)) & b((xa & xa) < (xa & xb)),
      "TTTTTT", "concatenations with metavalues");
    check(b(av(p + 2 downto p) < aw(p + 2 downto p)) & b(av(p downto 0) < aw(p downto 0)),
      "FT", "run-time slices with metavalues");
    check(im(maximum(vv)) & im(minimum(vv)) & im(maximum(vw)) & im(minimum(vw))
      & im(maximum(std_logic_vector'("-H"))) & im(minimum(std_logic_vector'("1U"))),
      "ZXZ0-U", "maximum and minimum of one vector");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_std_input_host_standard_input_20261127 ====
-- IEEE 1076-2008 16.4, 6.4.2.5: STD_INPUT is the logical name of the host
-- standard input, the file STD.TEXTIO.INPUT; a file object opened for
-- reading on it (here when its declaration is elaborated) reads the host
-- standard input, and no host file of that name is opened (opening one
-- used to stop the run: "cannot open SimIR text file 'STD_INPUT'"). The
-- reads are in a branch not taken, so the run does not wait for input.
-- Values verified on Vivado xsim 2025.2.1.
use std.textio.all;

entity vhdl_std_input_host_standard_input_20261127 is
end entity;

architecture test of vhdl_std_input_host_standard_input_20261127 is
begin
  process
    variable l : line;
    variable go : boolean := false;
    file host_input : text open read_mode is "STD_INPUT";
  begin
    if go then
      readline(input, l);
      report "read " & l.all;
      readline(host_input, l);
      report "read " & l.all;
    end if;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_std_logic_port_driver_initial_20261127 ====
-- IEEE 1076-2019 14.7.2, 6.5.2, 14.7.3.2, 14.7.5.2: a driver starts at the
-- default value of its own signal. A std_logic actual's own driver starts at
-- the actual's default and the drivers inside an instance whose out or inout
-- formal shares the actual start at the formal's default; the actual starts
-- at the resolution of all of them.
-- s_inout ('L', an inout formal without default whose instance drives 'Z')
-- and s_out (the same through an out formal) start at RESOLVED('L','U') =
-- 'U', become 'L' in the first delta when the formal's driver takes 'Z', and
-- '1' at 1 ns from the actual's own driver. s_nest (no driver of its own) has
-- one source, a nested instance's out formal with default '0' inside an out
-- formal with default '1' that nothing else drives: it starts at '0' and
-- takes '1' at 1 ns. Inside u_inout, the inout formal p reads the value of
-- its actual (14.7.3.2): 'U', then 'L' at 0 ns, then '1' at 1 ns.
-- Vivado xsim 2025.2.1 agrees; fsim started every driver
-- at the actual's resolved initial value, so s_inout and s_out stayed 'U'
-- until 1 ns, and resolved s_nest's two defaults to 'X'.
library ieee;
use ieee.std_logic_1164.all;
entity vhdl_slpdi_inout is
  port (p : inout std_logic; ok : out boolean := false);
end entity;
architecture a of vhdl_slpdi_inout is
begin
  p <= 'Z';

  process
  begin
    assert p = 'U'
      report "FAIL: formal p starts at " & std_logic'image(p) severity failure;
    wait on p;
    assert now = 0 ns and p = 'L'
      report "FAIL: formal p first event " & std_logic'image(p) & " at "
        & time'image(now) severity failure;
    wait on p;
    assert now = 1 ns and p = '1'
      report "FAIL: formal p second event " & std_logic'image(p) & " at "
        & time'image(now) severity failure;
    ok <= true;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_slpdi_out is
  port (p : out std_logic);
end entity;
architecture a of vhdl_slpdi_out is
begin
  process begin p <= 'Z'; wait; end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_slpdi_inner is
  port (q : out std_logic := '0');
end entity;
architecture a of vhdl_slpdi_inner is
begin
  process begin wait for 1 ns; q <= '1'; wait; end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_slpdi_mid is
  port (p : out std_logic := '1');
end entity;
architecture a of vhdl_slpdi_mid is
begin
  inner : entity work.vhdl_slpdi_inner port map (q => p);
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_std_logic_port_driver_initial_20261127 is
end entity;

architecture sim of vhdl_std_logic_port_driver_initial_20261127 is
  signal s_inout : std_logic := 'L';
  signal s_out : std_logic := 'L';
  signal s_nest : std_logic := 'Z';
  signal done : boolean_vector(0 to 2) := (others => false);
  signal formal_ok : boolean := false;
begin
  u_inout : entity work.vhdl_slpdi_inout port map (p => s_inout, ok => formal_ok);
  u_out : entity work.vhdl_slpdi_out port map (p => s_out);
  u_nest : entity work.vhdl_slpdi_mid port map (p => s_nest);
  s_inout <= '1' after 1 ns;
  s_out <= '1' after 1 ns;

  process
  begin
    assert s_inout = 'U'
      report "FAIL: s_inout starts at " & std_logic'image(s_inout) severity failure;
    wait on s_inout;
    assert now = 0 ns and s_inout = 'L'
      report "FAIL: s_inout first event " & std_logic'image(s_inout) & " at "
        & time'image(now) severity failure;
    wait on s_inout;
    assert now = 1 ns and s_inout = '1'
      report "FAIL: s_inout second event " & std_logic'image(s_inout) & " at "
        & time'image(now) severity failure;
    done(0) <= true;
    wait;
  end process;

  process
  begin
    assert s_out = 'U'
      report "FAIL: s_out starts at " & std_logic'image(s_out) severity failure;
    wait on s_out;
    assert now = 0 ns and s_out = 'L'
      report "FAIL: s_out first event " & std_logic'image(s_out) & " at "
        & time'image(now) severity failure;
    wait on s_out;
    assert now = 1 ns and s_out = '1'
      report "FAIL: s_out second event " & std_logic'image(s_out) & " at "
        & time'image(now) severity failure;
    done(1) <= true;
    wait;
  end process;

  process
  begin
    assert s_nest = '0'
      report "FAIL: s_nest starts at " & std_logic'image(s_nest) severity failure;
    wait on s_nest;
    assert now = 1 ns and s_nest = '1'
      report "FAIL: s_nest event " & std_logic'image(s_nest) & " at "
        & time'image(now) severity failure;
    done(2) <= true;
    wait;
  end process;

  process
  begin
    wait until done = (done'range => true) and formal_ok for 2 ns;
    assert done = (done'range => true) report "FAIL: not every actual changed"
      severity failure;
    assert formal_ok report "FAIL: the inout formal did not change"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_attribute_range_actual ====
-- IEEE 1076-2008 4.2.2.2, 5.3.2.2, 16.2.3: an object declared with the range
-- (or the reverse range) of an out, inout or in STRING formal has that
-- formal's direction, and passing it to another unconstrained STRING formal
-- passes those bounds: `string(o'range)` of an ascending actual ascends,
-- `string(o'reverse_range)` of a descending actual ascends. So does an alias
-- with such a subtype indication (6.6.2), and an object declared with the
-- alias's range.
entity bf_vhdl_string_attribute_range_actual is
end entity;

architecture sim of bf_vhdl_string_attribute_range_actual is
  function b(s : string) return string is
  begin
    return integer'image(s'left) & ":" & integer'image(s'right) & ":"
      & boolean'image(s'ascending) & ":" & s;
  end function;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & " want " & want severity failure;
  end procedure;

  procedure p(s : in string; o : out string; w_want, z_want : string) is
    variable w : string(o'range);
    variable z : string(o'reverse_range);
  begin
    for i in o'range loop
      w(i) := character'val(character'pos('a') + i);
      z(i) := character'val(character'pos('A') + i);
    end loop;
    check(b(w), w_want);
    check(b(z), z_want);
    o := w;
  end procedure;

  procedure q(o : inout string; want : string) is
    variable w : string(o'range);
  begin
    w := o;
    check(b(w), want);
  end procedure;

  procedure r(s : in string; want : string) is
    variable w : string(s'reverse_range);
  begin
    w := s;
    check(b(w), want);
  end procedure;
  procedure c(s : string; want : string) is
    alias a3 : string(s'range) is s;
    alias a4 : string(s'reverse_range) is s;
    variable q : string(a3'range) := s;
    variable z : string(a4'range);
  begin
    z := s;
    check(b(a3) & "|" & b(a4) & "|" & b(q) & "|" & b(z), want);
  end procedure;
begin
  process
    variable pa : string(1 to 6) := "abcdef";
    variable o1 : string(2 to 4);
    variable o2 : string(5 downto 2);
  begin
    p(pa, o1, "2:4:true:cde", "4:2:false:EDC");
    p(pa, o2, "5:2:false:fedc", "2:5:true:CDEF");
    q(o1, "2:4:true:cde");
    q(o2, "5:2:false:fedc");
    r(o1, "4:2:false:cde");
    r(o2, "2:5:true:fedc");
    c(pa, "1:6:true:abcdef|6:1:false:abcdef|1:6:true:abcdef|6:1:false:abcdef");
    c(o2, "5:2:false:fedc|2:5:true:fedc|5:2:false:fedc|2:5:true:fedc");
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_constant_copy_range ====
-- IEEE 1076-2008 5.3.2.2, 6.4.2.2, 9.2.5, 9.3.3.3: in a subprogram, a STRING
-- constant initialized by a copy of an unconstrained formal has the
-- formal's actual's index range, one initialized by a concatenation the
-- range 1 to its length; objects declared with such a constant's range (or
-- reverse range) have it, and an aggregate of OTHERS fills them.
entity bf_vhdl_string_constant_copy_range is
end entity;

architecture sim of bf_vhdl_string_constant_copy_range is
  function b(s : string) return string is
  begin
    return integer'image(s'left) & ":" & integer'image(s'right) & ":"
      & boolean'image(s'ascending) & ":" & s;
  end function;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & " want " & want severity failure;
  end procedure;

  procedure t(s : string; want_k, want_vk, want_rk, want_k2, want_v2 : string) is
    constant k : string := s & "!";
    variable vk : string(k'range) := (others => 'k');
    variable rk : string(k'reverse_range) := (others => 'r');
    constant k2 : string := s;
    variable v2 : string(k2'reverse_range);
  begin
    v2 := (others => 'v');
    check(b(k), want_k);
    check(b(vk), want_vk);
    check(b(rk), want_rk);
    check(b(k2), want_k2);
    check(b(v2), want_v2);
  end procedure;
begin
  process
    variable d : string(9 downto 6) := "wxyz";
  begin
    t("abc", "1:4:true:abc!", "1:4:true:kkkk", "4:1:false:rrrr", "1:3:true:abc",
      "3:1:false:vvv");
    t(d, "1:5:true:wxyz!", "1:5:true:kkkkk", "5:1:false:rrrrr", "9:6:false:wxyz",
      "6:9:true:vvvv");
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_constant_initializer_range ====
-- IEEE 1076-2008 5.3.2.2, 6.4.2.2, 8.5, 9.3.5, 9.3.6: a STRING constant of
-- the unconstrained subtype has its initial value's index range: a qualified
-- expression's or a conversion to STRING's is its operand's, a slice's is its
-- discrete range, and another constant's is that constant's (not 1 to its
-- length). Objects declared
-- with its range, and an unconstrained formal it is passed to, have it.
entity bf_vhdl_string_constant_initializer_range is
end entity;

architecture sim of bf_vhdl_string_constant_initializer_range is
  function b(s : string) return string is
  begin
    return integer'image(s'left) & ":" & integer'image(s'right) & ":"
      & boolean'image(s'ascending);
  end function;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & " want " & want severity failure;
  end procedure;

  constant ck : string(2 to 4) := "elb";
  constant cd : string(4 downto 2) := "dcb";
  -- Null ranges: a copy has the original's (audit r22 R22-P5).
  constant cn : string(5 to 4) := "";
  constant cnd : string(4 downto 5) := "";
  constant kn : string := cn;
  constant knd : string := cnd;

  procedure t(x : string; want_x : string) is
    constant kq : string := string'(x);
    constant kc : string := string(x);
    constant kk : string := ck;
    constant kd : string := cd;
    variable vd : string(kd'range) := "abc";
    constant ks : string := x(x'range);
    variable vs : string(ks'range);
    variable vq : string(kq'range);
    variable vc : string(kc'reverse_range) := (others => 'c');
    variable vk : string(kk'range) := (others => 'k');
  begin
    check(b(kq), want_x);
    check(integer'image(kq'left) & ":" & integer'image(kq'right), want_x(1 to 3));
    check(b(kc), want_x);
    check(b(vq), want_x);
    check(b(ks), want_x);
    check(b(vs), want_x);
    check(b(kk), "2:4:true");
    check(integer'image(kk'left), "2");
    check(b(vk), "2:4:true");
    assert vk = "kkk" report "vk value" severity failure;
    vk := (others => 'q');
    assert vk = "qqq" report "vk assignment" severity failure;
    vd := (others => 'd');
    check(b(vd), "4:2:false");
    assert vd = "ddd" report "vd assignment" severity failure;
    assert vc'left = x'right and vc'right = x'left report "vc range" severity failure;
  end procedure;
begin
  process
    variable d : string(9 downto 6) := "wxyz";
    variable vn : string(kn'range) := (others => 'n');
    variable vnd : string(knd'range) := (others => 'n');
  begin
    check(b(vn), "5:4:true");
    check(b(vnd), "4:5:false");
    vn := (others => 'm');
    vnd := (others => 'm');
    assert vn'length = 0 and vnd'length = 0 report "null lengths" severity failure;
    t(d, "9:6:false");
    t("abc", "1:3:true");
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_extremum_bounds ====
-- MAXIMUM and MINIMUM return the value of one of their operands (IEEE 1076-2008 5.3.2.4), with that
-- operand's index range, when they are given two STRING values.
entity bf_vhdl_string_extremum_bounds is
end entity;

architecture test of bf_vhdl_string_extremum_bounds is
  procedure check(s, text : string; left, right : integer; ascending : boolean) is
  begin
    assert s = text and s'left = left and s'right = right and s'ascending = ascending
      report s & integer'image(s'left) & " " & integer'image(s'right) severity failure;
  end procedure;
begin
  process
    variable s : string(1 to 5) := "hello";
    variable d : string(9 downto 5) := "world";
    variable n : integer := 2;
  begin
    n := n + 1;
    check(maximum(s(1 to 2), s(3 to 5)), "llo", 3, 5, true);
    check(maximum(s(1 to n - 1), s(n to 5)), "llo", 3, 5, true);
    check(minimum(s(1 to n - 1), s(n to 5)), "he", 1, 2, true);
    check(minimum(s(1 to 2), s(2 to 5)), "ello", 2, 5, true);
    check(maximum(s(3 to 2), s(5 to 5)), "o", 5, 5, true);
    check(maximum(s, d), "world", 9, 5, false);
    check(minimum(d, s), "hello", 1, 5, true);
    check(maximum(d(7 downto 5), s(n to 5)), "rld", 7, 5, false);
    check(minimum(maximum(s, d), d(8 downto 5)), "orld", 8, 5, false);
    report "PASS";
    wait;
  end process;
end architecture;
