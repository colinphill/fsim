-- fsim: top=vhdl_recursive_slice_local_bounds_20261128(sim) top=bf_vhdl_relation_of_runtime_range_slices(sim) top=bf_vhdl_results_to_interpreted_caller(sim) top=bf_vhdl_rows_call_results top=bf_vhdl_run_time_row_slices top=be_r5_vhdl_runtime_slice_copy(a) top=bf_vhdl_runtime_bound_actuals top=bf_vhdl_runtime_length_operands top=bf_vhdl_runtime_length_values(sim) top=bf_vhdl_runtime_range_defaults top=bf_vhdl_runtime_range_slice_equality_of_other_length(sim) top=bf_vhdl_runtime_slice_attributes top=bf_vhdl_runtime_slice_conversions top=m42_runtime_string_others_aggregate(test) top=m43_runtime_sized_locals(t) top=m44_runtime_sized_numeric(t) top=vhdl_runtime_string_formal_bounds_20261126(t) top=s01c_static_eval(t) top=s02b_type_marks(t) top=work.\Top.E\(\A.t\) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_recursive_slice_local_bounds_20261128 ====
-- IEEE 1076-2019 4.2.2.2, 8.5: an actual of an unconstrained array formal
-- gives the formal its index range, on every call. A recursive function
-- whose recursive actuals are slices with a bound computed in a local
-- variable (m := v'left + v'length / 2; bsum(v(v'left to m - 1))) passes
-- each slice with its own bounds, so the halving sum of 1..6 is 21, with
-- the variable assigned in the body and initialized in its declaration,
-- and with a result kept in a variable. Vivado xsim 2025.2.1 passes every
-- check.
entity vhdl_recursive_slice_local_bounds_20261128 is
end entity;

architecture sim of vhdl_recursive_slice_local_bounds_20261128 is
  type iv is array (natural range <>) of integer;
  function bsum(v : iv) return integer is
    variable m : integer;
  begin
    if v'length = 1 then
      return v(v'left);
    end if;
    m := v'left + v'length / 2;
    return bsum(v(v'left to m - 1)) + bsum(v(m to v'right));
  end function;
  function csum(v : iv) return integer is
    variable m : integer := v'left + v'length / 2;
    variable x : integer;
  begin
    if v'length = 1 then
      return v(v'left);
    end if;
    x := csum(v(v'left to m - 1));
    return x + csum(v(m to v'right));
  end function;
  constant c : iv(1 to 6) := (1, 2, 3, 4, 5, 6);
begin
  process
  begin
    assert bsum(c) = 21 report "FAIL: bsum" severity failure;
    assert csum(c) = 21 report "FAIL: csum" severity failure;
    report "bsum=" & integer'image(bsum(c)) & " csum=" & integer'image(csum(c));
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_relation_of_runtime_range_slices ====
--
-- A relation of two slices whose ranges only run time gives (a formal's
-- 'RANGE, written bounds of variables), of objects and function results of
-- static length: each slice has its own index range and elements; = and /=
-- compare lengths and elements, the ordering operators compare
-- lexicographically, a proper prefix ordering before the longer array
-- (IEEE 1076-2008 8.5, 9.2.3).
entity bf_vhdl_relation_of_runtime_range_slices is
end entity;

architecture sim of bf_vhdl_relation_of_runtime_range_slices is
  constant cn : bit_vector(3 to 2) := (others => '1');
  function id(s : bit_vector) return bit_vector is
  begin
    return s;
  end function;

  procedure check(tag : string; got, want : boolean; ok : inout boolean) is
  begin
    if got /= want then
      report tag & ": got " & boolean'image(got) & ", want "
        & boolean'image(want) severity error;
      ok := false;
    end if;
  end procedure;
begin
  process
    variable ok : boolean := true;
    variable v8 : bit_vector(1 to 8) := "10110100";
    variable w8 : bit_vector(8 downto 1) := "10110100";
    variable iv : integer_vector(0 to 5) := (4, 7, 2, 9, 7, 2);
    variable lo, hi : integer;
    variable calls : natural := 0;

    impure function counted(s : bit_vector) return bit_vector is
    begin
      calls := calls + 1;
      return s;
    end function;

    procedure same(x, y : bit_vector; ok : inout boolean) is
    begin
      -- x'range = 2 to 4 and y'range = 6 to 8: "011" and "100".
      check("v8(x) = v8(x)", v8(x'range) = v8(x'range), true, ok);
      check("v8(x) /= v8(x)", v8(x'range) /= v8(x'range), false, ok);
      check("v8(x) = v8(y)", v8(x'range) = v8(y'range), false, ok);
      check("v8(x) < v8(y)", v8(x'range) < v8(y'range), true, ok);
      check("v8(x) >= v8(y)", v8(x'range) >= v8(y'range), false, ok);
      check("id(v8)(x) = v8(x)", id(v8)(x'range) = v8(x'range), true, ok);
      check("id(v8)(x) /= v8(y)", id(v8)(x'range) /= v8(y'range), true, ok);
      check("v8(y) > id(v8)(x)", v8(y'range) > id(v8)(x'range), true, ok);
      check("id(v8)(x) <= id(v8)(x)", id(v8)(x'range) <= id(v8)(x'range), true, ok);
    end procedure;

    procedure prefixes(x, y : bit_vector; ok : inout boolean) is
    begin
      -- x'range = 1 to 2 ("10"), y'range = 1 to 4 ("1011").
      check("v8(x) = v8(y)", v8(x'range) = v8(y'range), false, ok);
      check("v8(x) < v8(y)", v8(x'range) < v8(y'range), true, ok);
      check("v8(y) <= v8(x)", v8(y'range) <= v8(x'range), false, ok);
    end procedure;

    procedure down(x : bit_vector; ok : inout boolean) is
    begin
      -- x'range = 7 downto 5: w8(7 downto 5) = "011" = v8(2 to 4).
      check("w8(x) = v8(2 to 4)", w8(x'range) = v8(2 to 4), true, ok);
      check("w8(x) = w8(x)", w8(x'range) = w8(x'range), true, ok);
    end procedure;

    procedure nulls(x : bit_vector; ok : inout boolean) is
    begin
      -- A null slice of a result of run-time length: the call is still
      -- evaluated (9.3.4). Of two null arrays neither is less than the
      -- other (9.2.3: a null left operand is less only than a non-null
      -- right operand); xsim agrees, nvc 1.23.1 answers TRUE for `<`.
      check("id(x)(cn) = cn", id(x)(cn'range) = cn, true, ok);
      check("cn /= id(x)(cn)", cn /= id(x)(cn'range), false, ok);
      check("counted(x)(cn) < cn", counted(x)(cn'range) < cn, false, ok);
      check("counted(x)(cn) <= cn", counted(x)(cn'range) <= cn, true, ok);
    end procedure;
  begin
    same(v8(2 to 4), v8(6 to 8), ok);
    nulls(v8(2 to 5), ok);
    if calls /= 2 then
      report "calls: got " & integer'image(calls) & ", want 2" severity error;
      ok := false;
    end if;
    prefixes(v8(1 to 2), v8(1 to 4), ok);
    down(w8(7 downto 5), ok);
    lo := 1;
    hi := 2;
    check("iv(lo to hi) = iv(lo+3 to hi+3)",
      iv(lo to hi) = iv(lo + 3 to hi + 3), true, ok);
    check("iv(lo to hi) < iv(lo-1 to hi-1)",
      iv(lo to hi) < iv(lo - 1 to hi - 1), false, ok);
    check("iv(lo-1 to hi) < iv(lo+2 to hi+3)",
      iv(lo - 1 to hi) < iv(lo + 2 to hi + 3), true, ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_results_to_interpreted_caller ====
-- IEEE 1076-2008 9.3.4, 4.2.1, 4.2.2: a call has the value the function
-- returns and an out or inout actual the value its formal ends with, also
-- when the calling process runs on another tier than the subprogram's
-- generated code (here null vectors as actuals keep it from compiling) and
-- for the calls after the code was compiled (KF-1219-13).
entity bf_vhdl_results_to_interpreted_caller is
end entity;

architecture sim of bf_vhdl_results_to_interpreted_caller is
  function length_of(x : bit_vector) return integer is
  begin
    return x'length;
  end function;

  function sum(a, b : integer) return integer is
    variable t : integer;
  begin
    t := a;
    t := t + b;
    return t;
  end function;

  procedure step(n : in integer; acc : inout integer; twice : out integer) is
    variable t : integer;
  begin
    t := acc + n;
    acc := t;
    twice := 2 * t;
  end procedure;
begin
  process
    variable v : bit_vector(6 downto 0) := "1010101";
    variable acc, want, twice : integer := 0;
    variable bad_length, bad_sum, bad_step : natural := 0;
  begin
    for i in 1 to 3000 loop
      if length_of(v) /= 7 or length_of(b"") /= 0 or length_of(v(i mod 7 downto 0)) /= i mod 7 + 1 then
        bad_length := bad_length + 1;
      end if;
      if sum(i, 3 * i) /= 4 * i then
        bad_sum := bad_sum + 1;
      end if;
      want := want + i mod 5;
      step(i mod 5, acc, twice);
      if acc /= want or twice /= 2 * want then
        bad_step := bad_step + 1;
        acc := want;
      end if;
    end loop;
    report "wrong lengths " & integer'image(bad_length) & " sums " & integer'image(bad_sum)
      & " steps " & integer'image(bad_step);
    assert bad_length = 0 and bad_sum = 0 and bad_step = 0 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_rows_call_results ====
-- IEEE 1076-2008 4.2.1, 5.3.2.2, 10.6.2.1: a function whose result is an array of unconstrained arrays returns a local
-- whose length only run time gives; locals of static and open rows take it, and each other, by position.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_rows_call_results is
end entity;

architecture sim of bf_vhdl_rows_call_results is
  type rows is array (natural range <>) of std_logic_vector;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & ", expected " & want severity failure;
  end procedure;

  function text(a : rows) return string is
    variable r : string(1 to a'length * 2);
    variable n : natural := 0;
  begin
    for i in a'range loop
      r(n * 2 + 1 to n * 2 + 2) := to_hstring(a(i));
      n := n + 1;
    end loop;
    return r;
  end function;

  function bytes(a : rows) return rows is
    constant ratio : natural := a(a'low)'length / 8;
    variable r : rows(0 to a'length * ratio - 1)(7 downto 0);
    variable word : std_logic_vector(a(a'low)'length - 1 downto 0);
  begin
    for i in 0 to a'length - 1 loop
      word := a(a'low + i);
      for j in 0 to ratio - 1 loop
        r(i * ratio + j) := word(8 * j + 7 downto 8 * j);
      end loop;
    end loop;
    return r;
  end function;

  procedure use_bytes(constant a : in rows; constant want : in string) is
    variable v : rows(0 to a'length * a(a'low)'length / 8 - 1)(7 downto 0);
    variable w : rows(v'length downto 1)(7 downto 0);
  begin
    v := bytes(a);
    check(text(v), want);
    w := v;
    check(text(w), want);
    w := bytes(a);
    check(to_hstring(w(w'high)), want(want'left to want'left + 1));
    check(text(w), want);
  end procedure;
begin
  process
  begin
    for pass in 1 to 2 loop
      use_bytes((0 => x"1234", 1 => x"abcd"), "3412CDAB");
      use_bytes((0 => x"12"), "12");
      use_bytes((5 => x"123456", 6 => x"789abc", 7 => x"def012"), "563412BC9A7812F0DE");
      wait for 1 ns;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_run_time_row_slices ====
-- A slice of a row of an array of arrays, where the bounds of the rows are known only when the object is elaborated
-- (IEEE 1076-2008 5.3.2.2, 8.4, 8.5), is read and assigned, also by an aggregate whose others choice takes the slice's
-- index range (9.3.3.3) and through the range of another row (16.2.3).
entity bf_vhdl_run_time_row_slices is end entity;
architecture sim of bf_vhdl_run_time_row_slices is
  type rows is array (natural range <>) of integer_vector;
  procedure check(a, b : in integer_vector; e : in rows) is
    constant n : natural := a'length;
    variable v : rows(0 to 1)(0 to a'length + b'length - 1) := (others => (others => 7));
    variable d : rows(1 downto 0)(a'length + b'length downto 1) := (others => (others => 7));
    variable w : integer_vector(0 to 1);
    variable p : integer_vector(0 to a'length + b'length - 1) := (others => 0);
  begin
    v(1)(0 to 2) := (4, 5, 6);
    assert v(1) = (4, 5, 6, 7, 7) and v(0) = (7, 7, 7, 7, 7) severity failure;
    w := v(1)(1 to n);
    assert w = (5, 6) severity failure;
    v(0)(b'range) := b;
    assert v(0) = (3, 8, 9, 7, 7) severity failure;
    v(0)(n to n + 2) := v(1)(0 to n);
    assert v(0) = (3, 8, 4, 5, 6) severity failure;
    v(1)(1 to 3) := v(1)(0 to 2);
    assert v(1) = (4, 4, 5, 6, 7) severity failure;
    v(0)(0 to n) := (others => 3);
    assert v(0) = (3, 3, 3, 5, 6) severity failure;
    v(n - 2)(1 to n) := (1 => 8, others => 9);
    assert v(0) = (3, 8, 9, 5, 6) severity failure;
    v(1) := (others => n);
    assert v(1) = (2, 2, 2, 2, 2) severity failure;
    v(1) := a & b;
    assert v(1) = (1, 2, 3, 8, 9) severity failure;
    v(0)(0 to n - 3) := a(0 to n - 3);
    assert v(0) = (3, 8, 9, 5, 6) severity failure;
    d(1)(5 downto 4) := a;
    d(0)(n downto 1) := (others => 1);
    assert d(1) = (1, 2, 7, 7, 7) and d(0) = (7, 7, 7, 1, 1) severity failure;
    p(e(0)'range) := e(1);
    assert p = (4, 5, 6, 0, 0) severity failure;
    p(1 to n + 1) := e(n - 2)(e(1)'range);
    assert p = (4, 1, 2, 3, 0) severity failure;
    p(0 to n) := (others => 2);
    p(a'range) := (others => 5);
    assert p = (5, 5, 2, 3, 0) severity failure;
  end procedure;
begin
  process
  begin
    check((1, 2), (3, 8, 9), ((1, 2, 3), (4, 5, 6)));
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_runtime_slice_copy ====
-- IEEE 1076-2008 8.4, 8.5, 10.5.2.2, 10.6.2.1: slices whose lengths are known
-- only at run time are assigned element by element, matched by position: an
-- element of an array of vectors at a run-time index (`m(i)(w - 1 downto
-- 0) := t(i)(w - 1 downto 0)`, Xilinx simprim X_RAMB16BWE), a signal slice
-- (`mem(h downto l) <= di(d_w - 1 downto 0)`, X_FIFO16), and an unconstrained
-- formal whose actual is an ascending or descending run-time slice (gate BE
-- R5, F-BE-R5-SLICE-COPY and F-BE-R5-DYNSLICE-SHAPED).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_runtime_slice_copy is end entity;
architecture a of be_r5_vhdl_runtime_slice_copy is
  type wide_t is array (3 downto 0) of std_logic_vector(7 downto 0);
  type narrow_t is array (3 downto 0) of std_logic_vector(3 downto 0);
  function narrow(n : integer; w : integer; t : wide_t) return narrow_t is
    variable m : narrow_t := (others => (others => '0'));
  begin
    for i in 0 to n - 1 loop
      m(i)(w - 1 downto 0) := t(i)(w - 1 downto 0);
    end loop;
    return m;
  end function;
  procedure write_ram(di : in std_logic_vector;
                      m : inout std_logic_vector) is
  begin
    m(di'length - 1 downto 0) := di;
  end procedure;
  signal mem : std_logic_vector(31 downto 0) := (others => 'X');
  signal di : std_logic_vector(15 downto 0) := x"C3A5";
  signal d_w : integer := 8;
begin
  process
    variable t : wide_t := (x"A5", x"3C", x"0F", x"96");
    variable m : narrow_t;
    variable ram : wide_t := (others => (others => '0'));
    variable dia : std_logic_vector(15 downto 0) := x"12A5";
    variable asc : std_logic_vector(0 to 15) := x"12A5";
    variable n : integer := 4;
    variable w : integer := 4;
    variable i : integer := 2;
    variable wr : integer := 0;
  begin
    m := narrow(n, w, t);
    assert m(3) = "0101" and m(2) = "1100" and m(1) = "1111" and m(0) = "0110"
      report "element prefix copy" severity failure;
    w := 8;
    write_ram(dia(w - 1 downto 0), ram(i));
    assert ram(2) = "10100101" report "descending formal copy" severity failure;
    i := 1;
    write_ram(asc(0 to w - 1), ram(i));
    assert ram(1) = "00010010" report "ascending formal copy" severity failure;
    w := 4;
    i := 3;
    write_ram(dia(w - 1 downto 0), ram(i));
    assert ram(3) = "00000101" report "partial formal copy" severity failure;
    wait for 1 ns;
    for k in 0 to 2 loop
      mem(((wr * d_w) + (d_w - 1)) downto (wr * d_w)) <= di((d_w - 1) downto 0);
      wr := wr + 1;
      wait for 1 ns;
    end loop;
    assert mem = "XXXXXXXX101001011010010110100101"
      report "signal slice copy" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_runtime_bound_actuals ====
-- An unconstrained formal takes its index range from the actual (IEEE
-- 1076-2019 4.2.2.2), also when the actual is a conversion (9.3.6: the
-- operand's bounds), a slice by the range of another formal (8.5), the last
-- value of a signal formal (16.2.4), a formal of an enclosing subprogram of
-- a protected type, or a null qualified value (9.3.5).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_runtime_bound_actuals is
end entity;

architecture a of bf_vhdl_runtime_bound_actuals is
  type pos_vector is array (natural range <>) of positive;
  type rows is array (natural range <>) of std_logic_vector;

  impure function seeds(n : natural) return pos_vector is
    variable r : pos_vector(0 to 1);
  begin
    r(0) := n;
    r(1) := n + 1;
    return r;
  end function;

  function facts(v : std_logic_vector) return integer is
  begin
    return v'length * 100 + v'left * 10 + v'right;
  end function;

  function sum(value : integer_vector) return integer is
    variable s : integer := value'length * 100;
  begin
    for i in 0 to value'length - 1 loop
      s := s + value(value'low + i);
    end loop;
    return s;
  end function;

  function part(s : std_logic_vector(7 downto 0); a : std_logic_vector)
    return integer is
  begin
    return facts(s(a'range));
  end function;

  function name(v : std_logic_vector; tail : boolean := true) return string is
    alias bits : std_logic_vector(v'length - 1 downto 0) is v;
  begin
    if tail then
      return to_string(bits) & ".";
    end if;
    return to_hstring(bits);
  end function;

  procedure last(signal s : in unsigned; constant expected : in string) is
    constant got : string
      := name(std_logic_vector(s'last_value)) & name(std_logic_vector(s), false);
  begin
    assert got = expected report got & " last" severity failure;
  end procedure;

  -- The rows of the formal are those of the actual; the alias's are its own.
  function first_row(constant t : in rows) return std_logic_vector is
    alias fixed : rows(0 to t'length - 1)(3 downto 0) is t;
  begin
    return fixed(0);
  end function;

  signal u8 : unsigned(7 downto 0) := x"3c";
begin
  process
    variable s : std_logic_vector(7 downto 0) := x"b7";
    variable n : natural := 3;
    variable pv : pos_vector(0 to 1);
    variable iv : integer_vector(0 to 1);
    variable one : integer_vector(3 to 3) := (others => 77);
    constant table : rows(0 to 1)(3 downto 0) := ("1010", "0101");
  begin
    assert sum(integer_vector(seeds(4))) = 209
      report integer'image(sum(integer_vector(seeds(4)))) severity failure;
    -- The elements, not the index range, bound a converted value (9.3.6).
    pv := pos_vector(integer_vector(seeds(40)));
    iv := integer_vector(pv);
    one := integer_vector(pos_vector(one));
    assert iv = (40, 41) and one(3) = 77 severity failure;
    assert part(s, s(n downto 1)) = 331 and part(s, s(6 downto 5)) = 265
      report integer'image(part(s, s(n downto 1))) severity failure;
    assert first_row(table) = "1010"
      report to_string(first_row(table)) severity failure;
    assert name(std_logic_vector'("")) = "." report "null" severity failure;
    last(u8, "00111100.3C");
    wait for 1 ns;
    u8 <= x"a5";
    wait for 1 ns;
    last(u8, "00111100.A5");
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_runtime_length_operands ====
-- Function results whose length only their evaluation gives as operands of NUMERIC_STD, and rows sized by a signal
-- formal (IEEE 1076-2008 4.2.1, 4.2.2.3, 5.3.2.2, 9.3.5, 16.8.5).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_runtime_length_operands is end entity;
architecture sim of bf_vhdl_runtime_length_operands is
  type rows is array (natural range <>) of std_logic_vector;
  function value(n, size : natural) return unsigned is
  begin
    return to_unsigned(n, size);
  end function;
  signal s : std_logic_vector(7 downto 0) := x"a5";
  signal t : std_logic_vector(3 downto 0) := "0110";
  procedure sample(signal v : in std_logic_vector; result : out std_logic_vector; parity : out std_logic) is
    variable history : rows(0 to 1)(v'range) := (others => (v'range => '0'));
    variable last : std_logic_vector(v'length - 1 downto 0);
  begin
    history(1) := v;
    history(0) := not v;
    last := history(0) xor history(1);
    parity := xor history(1);
    result := history(1);
    assert last = (last'range => '1') severity failure;
  end procedure;
begin
  process
    variable size : natural := 3;
    variable u : unsigned(7 downto 0);
    variable r8 : std_logic_vector(7 downto 0);
    variable r4 : std_logic_vector(3 downto 0);
    variable p : std_logic;
  begin
    size := size + 1;
    u := resize(value(5, size), 8);
    assert u = 5 and to_integer(value(9, size)) = 9 severity failure;
    u := resize(value(5, size) + 1, 8);
    assert u = 6 severity failure;
    assert to_integer(value(7, size) + value(3, size + 1)) = 10 severity failure;
    assert resize(unsigned'(value(3, size)), 6) = "000011" severity failure;
    assert to_integer(unsigned'(value(12, size))) = 12 and value(5, size) > 4 severity failure;
    assert resize(value(2, size) & value(1, size), 10) = "0000100001" severity failure;
    wait for 1 ns;
    sample(s, r8, p);
    assert r8 = x"a5" and p = '0' severity failure;
    sample(t, r4, p);
    assert r4 = "0110" and p = '0' severity failure;
    s <= x"01";
    wait for 1 ns;
    sample(s, r8, p);
    assert r8 = x"01" and p = '1' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_runtime_length_values ====
-- IEEE 1076-2008 4.2.1, 8.5, 9.2.3, 9.2.5, 10.6.2.1, 5.7, 16.7: values
-- whose length only their evaluation gives (the result of a function with
-- an unconstrained return type, a slice whose bounds are variables) as the
-- value assigned to a slice with run-time bounds (KF-1219-1), in
-- concatenations imaged by TO_STRING (KF-1219-4), and as the operand of a
-- STD_LOGIC_1164 conversion whose result is compared (KF-1219-5).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_runtime_length_values is
end entity;

architecture sim of bf_vhdl_runtime_length_values is
  function part(v : std_logic_vector; lo, hi : natural) return std_logic_vector is
    variable r : std_logic_vector(0 to hi - lo);
  begin
    for i in r'range loop
      r(i) := v(lo + i);
    end loop;
    return r;
  end function;

  function ones(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '1');
  begin
    r(0) := 'U';
    return r;
  end function;

  signal s : std_logic_vector(0 to 7) := (others => '-');
begin
  process
    constant u : std_logic_vector(0 to 7) := "0110Z1UX";
    constant x : std_logic_vector(0 to 7) := "0HLZ1011";
    variable e, want_e : std_logic_vector(0 to 7) := (others => '-');
    variable d, want_d : std_logic_vector(7 downto 0) := (others => '-');
    variable n : natural := 0;
  begin
    -- A call's result into slices of both directions, elements by position.
    for lo in 0 to 5 loop
      for len in 1 to 7 - lo loop
        e(0 to len - 1) := part(u, lo, lo + len - 1);
        d(lo + len downto lo + 1) := part(u, lo, lo + len - 1);
        for i in 0 to len - 1 loop
          want_e(i) := u(lo + i);
          want_d(lo + len - i) := u(lo + i);
        end loop;
        assert e = want_e report "e " & to_string(e) & " " & to_string(want_e)
          severity failure;
        assert d = want_d report "d " & to_string(d) & " " & to_string(want_d)
          severity failure;
        s(lo to lo + len - 1) <= part(u, 0, len - 1);
        wait for 1 ns;
        assert s(lo to lo + len - 1) = u(0 to len - 1) report "s " & to_string(s)
          severity failure;
      end loop;
    end loop;
    -- A concatenation with a call, as text.
    for k in 1 to 3 loop
      assert to_string(ones(k) & "Z") = to_string(ones(k)) & "Z" severity failure;
      assert to_string('0' & ones(k)) = "0" & to_string(ones(k)) severity failure;
      assert to_string(ones(k) & ones(k + 1)) = to_string(ones(k)) & to_string(ones(k + 1))
        severity failure;
    end loop;
    assert to_string(ones(3) & "Z") = "11UZ" severity failure;
    -- A conversion of a slice, compared with literals and images.
    for len in 1 to 8 loop
      if to_x01(x(0 to len - 1)) = "01" then
        n := n + len;
      end if;
      if to_x01(x(0 to len - 1)) /= "010" then
        n := n + 100;
      end if;
      if to_x01(x(0 to len - 1)) < "010" then
        n := n + 10000;
      end if;
    end loop;
    assert n = 20702 report "conversions " & integer'image(n) severity failure;
    assert to_string(to_x01(x(0 to n mod 7))) = "010X1" or n mod 7 /= 4
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_runtime_range_defaults ====
-- The implicit initial value of an object, and of each of its scalar subelements, is the left bound
-- of its subtype (IEEE 1076-2008 6.4.2.3) also when that bound is known only when the subtype's
-- declaration is elaborated (14.4.2.1): an enumeration range, the object an allocator creates
-- (9.3.7) and the elements of an array of run-time length.
entity bf_vhdl_runtime_range_defaults is
end entity;

architecture test of bf_vhdl_runtime_range_defaults is
  type color is (red, green, blue, black);

  procedure enumerations(low, high : color; ch : character) is
    subtype up is color range low to high;
    subtype down is color range high downto low;
    subtype text_range is character range ch to 'z';
    type pair is record
      a : up;
      b : color range high downto low;
      c : integer range 3 to 9;
      d : text_range;
    end record;
    type row is array (1 to 3) of down;
    type rows is array (1 to 2) of pair;
    variable u : up;
    variable d : down;
    variable t : text_range;
    variable p : pair;
    variable r : row;
    variable n : rows;
    procedure none(variable result : out up) is
    begin
    end procedure;
  begin
    assert u = low and d = high and t = ch report "scalar variables" severity failure;
    assert p.a = low and p.b = high and p.c = 3 and p.d = ch report "record elements" severity failure;
    assert r(1) = high and r(3) = high report "array elements" severity failure;
    assert n(1).a = low and n(2).b = high and n(2).d = ch report "nested elements" severity failure;
    u := high;
    none(u);
    assert u = low report "out formal" severity failure;
    d := low;
    assert d = low report "assignment" severity failure;
  end procedure;

  procedure allocated(n : integer; c : color) is
    subtype loc is integer range n to 1000;
    type pair is record
      x : loc;
      y : integer range n * 2 to 2000;
      z : color range c to black;
    end record;
    type row is array (1 to 3) of loc;
    type pair_access is access pair;
    type row_access is access row;
    variable p : pair_access := new pair;
    variable r : row_access := new row;
  begin
    assert p.x = n and p.y = 2 * n and p.z = c report "allocated record" severity failure;
    assert r(1) = n and r(3) = n report "allocated array" severity failure;
    deallocate(p);
    deallocate(r);
  end procedure;

  procedure lengths(n : integer; c : color) is
    subtype loc is integer range n to 1000;
    subtype hue is color range c to black;
    type open_row is array (natural range <>) of loc;
    type counted is array (1 to n) of loc;
    type falling is array (n downto 1) of integer range n * 3 to 1000;
    type hues is array (1 to n) of hue;
    variable o : open_row(1 to n);
    variable k : counted;
    variable f : falling;
    variable h : hues;
  begin
    for i in 1 to n loop
      assert o(i) = n and k(i) = n and f(i) = 3 * n and h(i) = c
        report "element " & integer'image(i) severity failure;
    end loop;
  end procedure;
begin
  process
  begin
    enumerations(green, black, 'q');
    enumerations(red, blue, 'a');
    allocated(3, blue);
    allocated(-7, green);
    lengths(3, blue);
    lengths(2, green);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_runtime_range_slice_equality_of_other_length ====
-- A slice by a formal's range compared for equality with an array of static
-- length: arrays of different lengths are unequal, with no error (9.2.3);
-- equal lengths compare their elements.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_runtime_range_slice_equality_of_other_length is
end entity;

architecture sim of bf_vhdl_runtime_range_slice_equality_of_other_length is
  type iv is array (natural range <>) of integer;
  constant b8 : bit_vector(1 to 8) := "10110100";
  constant l8 : std_logic_vector(1 to 8) := "10XZ01UH";
  constant i8 : iv(1 to 8) := (1, 2, 3, 4, 5, 6, 7, 8);
begin
  process
    variable w24 : bit_vector(2 to 4);
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(x : bit_vector) is
      variable v2 : bit_vector(1 to 2) := "01";
    begin
      check(not (b8(x'range) = v2), "bit = shorter");
      check(b8(x'range) /= v2, "bit /= shorter");
      check(not (b8(x'range) = b8), "bit = longer");
      check(b8(x'range) = "011", "bit = same length");
      check(not ("01" = b8(x'range)), "shorter = bit");
      check(not (l8(x'range) = l8(1 to 2)), "slv = shorter");
      check(l8(x'range) /= "0XZ01", "slv /= longer");
      check(l8(x'range) = "0XZ", "slv = same length");
      check(not (i8(x'range) = i8(5 to 6)), "int = shorter");
      check(i8(x'range) /= (2, 3), "int /= aggregate");
      check(i8(x'range) = i8(2 to 4), "int = same length");
    end procedure;
  begin
    u(w24);
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_runtime_slice_attributes ====
-- Array attributes of slices of objects, and of rows of objects, whose bounds only run time gives
-- (IEEE 1076-2008 8.5, 16.2.3): the slice's range is its discrete range, a null slice has length 0.
entity bf_vhdl_runtime_slice_attributes is end entity;
architecture test of bf_vhdl_runtime_slice_attributes is
  type rows is array (natural range <>) of bit_vector;
  type switches is array (boolean range <>) of integer;

  procedure of_rows(a : rows; i : natural) is
  begin
    assert a(i)(a'element'left to a'element'left + 1)'length = 2 severity error;
    assert a(i)(a'element'left to a'element'left + 1)'left = a'element'left severity error;
    assert a(i)(a'element'range)'length = a'element'length severity error;
    assert a(i)(1 to 2)'length = 2 and a(i)(1 to 2)'right = 2 severity error;
    assert a(i)(i to i + 1)'length = 2 and a(i)(i to i + 1)'low = i severity error;
    assert a(i)(i + 1 to i)'length = 0 and a(i)(i + 1 to i)'left = i + 1 severity error;
    assert a(i)(i to i + 1)'ascending severity error;
  end procedure;

  procedure of_vector(a : bit_vector; n : natural) is
  begin
    assert a(a'left downto a'left - 1)'length = 2 severity error;
    assert a(a'left downto a'left - n)'right = a'left - n severity error;
    assert a(a'left downto a'left - n)'high = a'left severity error;
    assert a(a'range)'length = a'length severity error;
    assert a(a'range)'left = a'left severity error;
    assert not a(n + 1 downto n)'ascending severity error;
    assert a(n downto n + 1)'length = 0 severity error;
  end procedure;

  procedure of_switches(a : switches; last : boolean) is
  begin
    assert a(false to last)'length = boolean'pos(last) + 1 severity error;
    assert a(false to last)'right = last severity error;
    assert a(last to last)'left = last severity error;
  end procedure;
begin
  process is
    variable word : bit_vector(6 downto 2) := "10110";
  begin
    of_rows((bit_vector'("1010"), bit_vector'("0111")), 1);
    of_vector(word, 2);
    of_switches((4, 5), true);
    of_switches((4, 5), false);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_runtime_slice_conversions ====
-- IEEE 1076-2008 8.5, 9.3.6: a slice whose bounds are known only when it is
-- evaluated converts to another unconstrained array type, with its elements
-- and its bounds, as an actual, an operand and an assigned value.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_runtime_slice_conversions is end entity;
architecture sim of bf_vhdl_runtime_slice_conversions is
  type int_array is array (natural range <>) of integer;
  type nat_array is array (natural range <>) of natural;
  function digits_of(v : nat_array) return integer is
    variable t : integer := 0;
  begin
    for i in v'range loop
      t := t * 10 + v(i);
    end loop;
    return t;
  end function;
  -- 100 * the number of ones + 10 * 'left + 'right
  function count(v : std_logic_vector) return integer is
    variable t : integer := 0;
  begin
    for i in v'range loop
      if v(i) = '1' then
        t := t + 1;
      end if;
    end loop;
    return t * 100 + v'left * 10 + v'right;
  end function;
  function count_unsigned(v : unsigned) return integer is
  begin
    return count(std_logic_vector(v));
  end function;
begin
  process
    variable v : int_array(0 to 5) := (0, 1, 2, 3, 4, 5);
    variable w : nat_array(0 to 2) := (9, 9, 9);
    variable u : unsigned(7 downto 0) := x"b7";
    variable s : std_logic_vector(7 downto 0) := x"b7";
    variable n : natural := 3;
  begin
    wait for 1 ns;
    assert digits_of(nat_array(v(1 to n))) = 123 report "actual" severity failure;
    assert digits_of(nat_array(v(n to 2))) = 0 report "null slice" severity failure;
    assert count(std_logic_vector(u(n downto 1))) = 231
      report "vector actual" severity failure;
    assert count_unsigned(unsigned(s(n downto 1))) = 231
      report "passed on" severity failure;
    assert to_integer(unsigned(s(n downto 1))) = 3
      report "to_integer" severity failure;
    assert to_integer(signed(s(n - 1 downto 0))) = -1
      report "signed to_integer" severity failure;
    assert unsigned(s(n downto 1)) + 1 = 4 report "sum" severity failure;
    assert nat_array(v(1 to n)) = (1, 2, 3) report "relation" severity failure;
    w(0 to n - 2) := nat_array(v(n to n + 1));
    assert digits_of(w) = 349 report "assigned slice" severity failure;
    u(n downto 0) := unsigned(s(7 downto 7 - n));
    assert u = x"bb" report "assigned vector slice" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m42_runtime_string_others_aggregate ====
-- IEEE 1076-2008 9.3.3.3: an aggregate whose only choice is OTHERS takes
-- its index range from its context; as the initial value of a STRING
-- variable whose index range is known only at run time
-- (`string(1 to n)` with a formal n), it has as many elements as that
-- range has values, each the association's CHARACTER value. A null range
-- gives the null string.
-- Values verified on Vivado xsim 2025.2.1.
entity m42_runtime_string_others_aggregate is
end entity;

architecture test of m42_runtime_string_others_aggregate is
    function mk(n : integer) return string is
        variable r : string(1 to n) := (others => '1');
    begin
        return r;
    end function;
    function fill(n : integer; c : character) return string is
        variable r : string(n downto 1) := (others => c);
    begin
        return r;
    end function;
begin
    process
        variable n : integer := 3;
        variable z : integer := 0;
    begin
        assert mk(n) = "111" report "mk" severity failure;
        assert mk(n)'length = 3 report "mk length" severity failure;
        assert fill(n + 1, 'q') = "qqqq" report "fill" severity failure;
        assert mk(z) = "" and mk(z)'length = 0 report "null" severity failure;
        report "M " & mk(n) & " " & fill(2, 'x') & " " & integer'image(mk(z)'length);
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== m43_runtime_sized_locals ====
-- IEEE 1076-2008 14.4.2.5, 5.3.2.2, 8.5, 9.2.5, 10.6.2.1, 16.8.5: locals of
-- subprograms whose index ranges are known only when the subprogram is
-- called (no access type in the design): UNSIGNED, SIGNED and
-- STD_LOGIC_VECTOR objects, element and whole assignment, slices,
-- concatenation, TO_INTEGER and 'LENGTH / 'RANGE / 'LEFT (F-K-V120).
-- Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m43_runtime_sized_locals is
end entity m43_runtime_sized_locals;

architecture t of m43_runtime_sized_locals is
  -- The binary value of the characters '1' of s, left first.
  function f(s : string) return integer is
    variable u : unsigned(s'length - 1 downto 0) := (others => '0');
  begin
    for i in s'range loop
      if s(i) = '1' then
        u := u(u'left - 1 downto 0) & '1';
      else
        u := u(u'left - 1 downto 0) & '0';
      end if;
    end loop;
    return to_integer(u);
  end function;

  function g(n : integer) return integer is
    variable v : std_logic_vector(n - 1 downto 0) := (others => '0');
    variable s : signed(1 to n) := (others => '1');
    variable u : unsigned(n downto 1);
    variable c : integer := 0;
  begin
    v(0) := '1';
    v(v'left) := '1';
    u := unsigned(v);
    for i in u'range loop
      if u(i) = '1' then
        c := c + 1;
      end if;
    end loop;
    assert v'length = n and u'left = n and s'left = 1
      report "bounds" severity error;
    s(n) := '0';
    -- s is all ones but its last element: -2.
    return to_integer(u) * 100 + c * 10 - to_integer(s);
  end function;
begin
  process
    variable v : string(1 to 4) := "1001";
    variable n : integer := 3;
    variable ok : boolean := true;
  begin
    -- "3": '1' is not '3', so 0; "001" is 1.
    ok := ok and f(integer'image(n)) = 0;
    ok := ok and f(integer'image(11)) = 3;
    ok := ok and f(v(2 to n + 1)) = 1;
    ok := ok and f(v) = 9;
    -- n = 3: v = "101" (5), two ones, s = -2: 500 + 20 + 2.
    ok := ok and g(n) = 522;
    n := 5;
    -- v = "10001" (17): 1700 + 20 + 2.
    ok := ok and g(n) = 1722;
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture t;


-- ==== m44_runtime_sized_numeric ====
-- IEEE 1076-2008 16.8.5 and G.2 (IEEE.NUMERIC_STD and its body) on operands
-- whose lengths are known only when a subprogram is called (5.3.2.2,
-- 14.4.2.5): arithmetic, relational, shift, rotate, RESIZE, TO_UNSIGNED and
-- TO_SIGNED with UNSIGNED and SIGNED locals sized by a function argument
-- and by the length of a STRING argument, mixed with static vectors,
-- elements and integers (F-K-V120). Confirmed on Vivado xsim 2025.2.1,
-- except "/" and "mod" (L: NATURAL; R: UNSIGNED) with n = 4, where the
-- integer needs more elements than the vector: the body (A.24, A.36)
-- computes in UNSIGNED_NUM_BITS(L) elements and gives 2 and 1; xsim's
-- built-in package gives 0.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m44_runtime_sized_numeric is
end entity m44_runtime_sized_numeric;

architecture t of m44_runtime_sized_numeric is
begin
  process
    variable failures : natural := 0;

    procedure check(name : string; got, expected : integer) is
    begin
      if got /= expected then
        report name & " = " & integer'image(got) & ", expected "
          & integer'image(expected) severity error;
        failures := failures + 1;
      end if;
    end procedure;

    -- Arithmetic of n-element UNSIGNED values, with integers and an element.
    procedure arith(n : integer) is
      variable a : unsigned(n - 1 downto 0) := to_unsigned(11, n);
      variable b : unsigned(n - 1 downto 0) := to_unsigned(6, n);
      variable w : unsigned(2 * n - 1 downto 0);
      variable r : unsigned(n - 1 downto 0);
      constant one : std_ulogic := '1';
    begin
      r := a + b;
      check("a+b", to_integer(r), 17 mod 2 ** n);
      r := a - b;
      check("a-b", to_integer(r), 5);
      r := b - a;
      check("b-a", to_integer(r), 2 ** n - 5);
      w := a * b;
      check("a*b", to_integer(w), 66);
      r := a / b;
      check("a/b", to_integer(r), 1);
      r := a rem b;
      check("a rem b", to_integer(r), 5);
      r := a mod 4;
      check("a mod 4", to_integer(r), 3);
      r := 20 - a;
      check("20-a", to_integer(r), 9);
      r := a + 1;
      check("a+1", to_integer(r), 12);
      r := a + one;
      check("a+'1'", to_integer(r), 12);
      w := 3 * a;
      check("3*a", to_integer(w), 33);
      r := 23 / a;
      check("23/a", to_integer(r), 2);
      r := 23 mod a;
      check("23 mod a", to_integer(r), 1);
    end procedure;

    -- SIGNED: abs, negation, division, rem and mod with signs, a static
    -- operand of another length.
    procedure sarith(n : integer) is
      variable a : signed(n - 1 downto 0) := to_signed(-7, n);
      variable b : signed(1 to n) := to_signed(3, n);
      variable s : signed(3 downto 0) := "0010";
      variable r : signed(n - 1 downto 0);
      variable w : signed(2 * n - 1 downto 0);
    begin
      r := abs a;
      check("abs a", to_integer(r), 7);
      r := -b;
      check("-b", to_integer(r), -3);
      r := a / b;
      check("a/b", to_integer(r), -2);
      r := a mod b;
      check("a mod b", to_integer(r), 2);
      r := a rem b;
      check("a rem b", to_integer(r), -1);
      r := a + s;
      check("a+s", to_integer(r), -5);
      r := s - a;
      check("s-a", to_integer(r), 9);
      w := a * 2;
      check("a*2", to_integer(w), -14);
      r := a mod (-3);
      check("a mod -3", to_integer(r), -1);
      r := a - (-4);
      check("a-(-4)", to_integer(r), -3);
    end procedure;

    -- Relations, STD_MATCH, shifts, rotates and RESIZE.
    procedure rel(s : string) is
      variable a : unsigned(s'length - 1 downto 0) := (others => '0');
      variable b : unsigned(s'length + 1 downto 0) := (others => '1');
      variable c : signed(s'length - 1 downto 0) := (others => '1');
      variable x : unsigned(s'length - 1 downto 0);
      variable y : signed(s'length - 1 downto 0);
    begin
      a(0) := '1';
      a(a'left) := '1';
      -- s'length = 4: a = 1001 (9), b = 111111 (63), c = -1.
      check("a<b", boolean'pos(a < b), 1);
      check("a<=9", boolean'pos(a <= 9), 1);
      check("a>8", boolean'pos(a > 8), 1);
      check("a>9", boolean'pos(a > 9), 0);
      check("c>=-1", boolean'pos(c >= -1), 1);
      check("a=9", boolean'pos(a = 9), 1);
      check("c/=-2", boolean'pos(c /= -2), 1);
      check("a=b", boolean'pos(a = b), 0);
      check("b>a", boolean'pos(b > a), 1);
      check("16>a", boolean'pos(16 > a), 1);
      check("a<100", boolean'pos(a < 100), 1);
      check("std_match", boolean'pos(std_match(a, unsigned'("1--1"))), 1);
      check("std_match 2", boolean'pos(std_match(a, unsigned'("0--1"))), 0);
      x := shift_left(a, 1);
      check("shift_left", to_integer(x), 2);
      x := shift_right(a, 1);
      check("shift_right", to_integer(x), 4);
      x := rotate_left(a, 1);
      check("rotate_left", to_integer(x), 3);
      x := rotate_right(a, 1);
      check("rotate_right", to_integer(x), 12);
      y := shift_right(c, 2);
      check("shift_right signed", to_integer(y), -1);
      y := shift_left(c, 2);
      check("shift_left signed", to_integer(y), -4);
      x := a sll 2;
      check("sll", to_integer(x), 4);
      x := a srl 3;
      check("srl", to_integer(x), 1);
      x := a ror 2;
      check("ror", to_integer(x), 6);
      x := a rol 6;
      check("rol", to_integer(x), 6);
      x := a sll -1;
      check("sll -1", to_integer(x), 4);
      check("resize 2", to_integer(resize(a, 2)), 1);
      check("resize 7", to_integer(resize(c, 7)), -1);
      check("resize signed 2", to_integer(resize(signed(a), 2)), -1);
    end procedure;

    -- TO_UNSIGNED and TO_SIGNED with a size known only at run time.
    procedure conv(n : integer) is
      variable u : unsigned(n - 1 downto 0) := to_unsigned(5, n);
      variable v : signed(n downto 0) := to_signed(-3, n + 1);
    begin
      check("u", to_integer(u), 5);
      check("v", to_integer(v), -3);
      check("to_unsigned", to_integer(to_unsigned(13, n)), 13);
      check("to_signed", to_integer(to_signed(-3, n + 1)), -3);
      check("resize n", to_integer(resize(v, n + 3)), -3);
    end procedure;
    variable n : integer := 5;
  begin
    arith(n);
    arith(4);
    sarith(n);
    rel("abcd");
    conv(4);
    n := 6;
    conv(n);
    if failures = 0 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture t;


-- ==== vhdl_runtime_string_formal_bounds_20261126 ====
-- IEEE 1076-2008 4.2.2.2, 5.3.2.2, 6.5.6.2, 16.2.3: an unconstrained STRING
-- formal takes the index range and direction of its actual, also when the
-- actual's bounds are known only at run time (a slice with a variable bound,
-- a slice of a formal, a local whose constraint reads a formal), in both
-- directions and through a chain of calls; 'LEFT, 'RIGHT, 'LOW, 'HIGH,
-- 'ASCENDING, 'RANGE and indexing read that range. Expected values from the
-- LRM; also run on Vivado xsim 2025.2.1 (xvhdl --2008), which prints the
-- same three strings.
entity vhdl_runtime_string_formal_bounds_20261126 is
end entity;

architecture t of vhdl_runtime_string_formal_bounds_20261126 is
  function attrs(v : string) return string is
    variable acc : string(1 to 2);
    variable n : natural := 0;
  begin
    for i in v'range loop
      n := n + 1;
    end loop;
    acc := v(v'left) & v(v'right);
    return integer'image(v'left) & " " & integer'image(v'right) & " "
      & integer'image(v'low) & " " & integer'image(v'high) & " "
      & integer'image(boolean'pos(v'ascending)) & " "
      & integer'image(n) & " " & acc;
  end;
  function fwd(w : string) return string is
  begin
    return attrs(w);
  end;
  function slc(val : string) return string is
    variable k : integer := 2;
  begin
    return attrs(val(k to val'length)) & " | " & attrs(val(2 to 3))
      & " | " & fwd(val(k to 3));
  end;
  function loc(val : string) return string is
    variable t : string(val'length + 4 downto 5);
    variable u : string(val'length + 4 to val'length + 6);
  begin
    t := val;
    u := val;
    return integer'image(t'left) & " " & integer'image(t'right) & " "
      & t(7) & t(5) & " " & integer'image(u'left) & " " & u(u'right)
      & " | " & attrs(t) & " | " & fwd(u);
  end;
  function dn(val : string) return string is
    variable k : integer := 6;
  begin
    return attrs(val(k downto 5));
  end;
begin
  process
    variable d : string(7 downto 5) := "042";
  begin
    assert slc(integer'image(1234))
      = "2 4 2 4 1 3 24 | 2 3 2 3 1 2 23 | 2 3 2 3 1 2 23"
      report "slice: " & slc(integer'image(1234)) severity error;
    assert loc(integer'image(123))
      = "7 5 13 7 3 | 7 5 5 7 0 3 13 | 7 9 7 9 1 3 13"
      report "local: " & loc(integer'image(123)) severity error;
    assert dn(d) & " | " & fwd(d)
      = "6 5 5 6 0 2 42 | 7 5 5 7 0 3 02"
      report "down: " & dn(d) & " | " & fwd(d) severity error;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_h6_s01c_static_eval ====
-- IEEE 1076-2008 15.4.3, 9.4: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): static evaluation through extended constants and record elements. Gate BE H6 LRM-risk probe s01c_static_eval. Vivado xsim 2025.2.1 passes.
package \Pk.s\ is
  constant n : integer := 3;
  constant \N.e\ : integer := 2;
  type r is record \E.f\ : integer; g : integer; end record;
  constant \R.c\ : r := (\E.f\ => 1, g => 5);
end package;
entity s01_leaf is generic (g : integer := 0); port (o : out integer); end entity;
architecture a of s01_leaf is begin o <= g; end architecture;
entity s01c_static_eval is end entity;
architecture t of s01c_static_eval is
  constant \K.n\ : integer := 4;
  signal v : bit_vector(0 to \K.n\);
  signal w : bit_vector(0 to work.\Pk.s\.n);
  signal u : bit_vector(1 to work.\Pk.s\.\N.e\);
  subtype st is integer range 0 to work.\Pk.s\.\R.c\.g;
  signal o1, o2 : integer := 0;
begin
  G1 : for i in 0 to work.\Pk.s\.n generate
    constant m : integer := i;
  begin
  end generate;
  G2 : if work.\Pk.s\.\R.c\.\E.f\ = 1 generate
    U1 : entity work.s01_leaf generic map (g => work.\Pk.s\.\N.e\ + work.\Pk.s\.\R.c\.g) port map (o => o1);
  end generate;
  U2 : entity work.s01_leaf generic map (g => \K.n\) port map (o => o2);
  process begin
    wait for 1 ns;
    if v'length = 5 and w'length = 4 and u'length = 2 and st'high = 5 and o1 = 7 and o2 = 4 then
      report "PASS";
    else
      report "FAIL " & integer'image(v'length) & integer'image(w'length) & integer'image(u'length) & integer'image(st'high) & integer'image(o1) & integer'image(o2);
    end if;
    wait;
  end process;
end architecture;


-- ==== be_h6_s02b_type_marks ====
-- IEEE 1076-2008 15.4.3, 6.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): extended type and subtype marks in declarations and conversions. Gate BE H6 LRM-risk probe s02b_type_marks. Vivado xsim 2025.2.1 passes.
package \Pk.t\ is
  type \T.y\ is range 0 to 9;
  type \A.r\ is array (natural range <>) of \T.y\;
end package;
use work.\Pk.t\.all;
entity s02b_type_marks is end entity;
architecture t of s02b_type_marks is
  subtype \S.u\ is \T.y\ range 1 to 4;
  type rec is record e : work.\Pk.t\.\T.y\; end record;
  signal a : \A.r\(0 to 2) := (others => 3);
  signal r : rec := (e => 7);
  function f(x : \S.u\) return work.\Pk.t\.\T.y\ is begin return x + 1; end function;
begin
  process
    variable i : integer;
    variable q : \T.y\;
  begin
    wait for 1 ns;
    i := integer(r.e);
    q := \T.y\'(2);
    if \S.u\'high = 4 and \S.u\'low = 1 and a'length = 3 and a(1) = 3 and i = 7 and q = 2
       and f(3) = 4 and \T.y\(i) = 7 then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;


-- ==== be_h6_s03a_extended_top ====
-- IEEE 1076-2008 15.4.3, 14.2: an extended entity name containing '.' is
-- one identifier and names the design root as written, with its library
-- and extended architecture. Gate BE H6
-- LRM-risk probe s03a (found E7, E10: top selection, root alias and the
-- artifact root-alias check). Vivado xsim 2025.2.1 passes.
entity \Top.E\ is
end entity;

architecture \A.t\ of \Top.E\ is
begin
  process
  begin
    report "PASS";
    wait;
  end process;
end architecture;
