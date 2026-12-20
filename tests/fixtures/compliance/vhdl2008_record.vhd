-- fsim: top=bf_vhdl_record_array_concatenation top=bf_vhdl_record_array_element_sensitivity top=bf_vhdl_record_element_assignment_function(t) top=bf_vhdl_record_element_run_time_slices top=bf_vhdl_record_integer_element_beside_std_logic(sim) top=bf_vhdl_record_nine_valued_default(sim) top=m43_record_element_constraint_lexical_steps(sim) top=record_array_member_dynamic_index(sim) top=vhdl_record_basic_extended_elements_20261128(sim) top=record_defaults_and_resolution(sim) top=vhdl_record_element_collision_aggregates_20261128(sim) top=vhdl_record_element_collision_binding_20261128_cfg top=vhdl_record_element_collision_constraints_20261128(sim) top=vhdl_record_element_collision_generics_20261128(sim) top=vhdl_record_element_collision_objects_20261128(sim) top=vhdl_record_element_collision_ports_20261128(sim) top=vhdl_record_standard_scalar_element_subtypes top=records_arrays_and_values(sim) top=bf_vhdl_recursive_signal_param_wait(sim) top=bf_vhdl_recursive_swap_wide_in(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_record_array_concatenation ====
-- Chains of "&" over arrays of records as actuals of an unconstrained formal (IEEE 1076-2008 4.2.2.2, 9.2.5).
entity bf_vhdl_record_array_concatenation is end entity;
architecture sim of bf_vhdl_record_array_concatenation is
  type item is record
    value : integer;
    flags : bit_vector(1 to 3);
  end record;
  type items is array (natural range <>) of item;
  function one(n : integer) return items is
    variable result : items(0 to 0) := (others => (n, "101"));
  begin
    return result;
  end function;
  function many(count : natural) return items is
    variable result : items(1 to count);
  begin
    for i in result'range loop
      result(i) := (i, "011");
    end loop;
    return result;
  end function;
  function digits(a : items) return integer is
    variable result : integer := 0;
  begin
    for i in a'range loop
      result := result * 10 + a(i).value;
    end loop;
    return result;
  end function;
  procedure check(constant a : in items; length, value : in integer) is
  begin
    assert a'length = length and digits(a) = value severity failure;
    assert a(a'right).flags(3) = '1' severity failure;
  end procedure;
begin
  process
    variable v : items(0 to 1) := ((4, "001"), (5, "111"));
    variable n : natural := 2;
  begin
    n := n + 1;
    check(one(1) & one(2) & one(3), 3, 123);
    check(one(1) & (one(2) & one(3)), 3, 123);
    check(one(1) & v & one(9) & v, 6, 145945);
    check((v & v) & item'(3, "001"), 5, 45453);
    check(item'(7, "001") & v & v(0), 4, 7454);
    check(many(n) & one(8) & v, 6, 123845);
    check(one(8) & many(n) & many(n - 1), 6, 812312);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_record_array_element_sensitivity ====
-- IEEE 1076-2008 8.3, 8.4, 10.2, 16.2.4: an element or slice of an array inside a record signal is that part of the
-- signal in a sensitivity list, a wait statement, a signal attribute and a signal parameter.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_record_array_element_sensitivity is
end entity;

architecture sim of bf_vhdl_record_array_element_sensitivity is
  type rec is record
    a : std_logic_vector(7 downto 0);
    n : integer;
  end record;
  type recs is array (0 to 1) of rec;
  type counts is array (1 to 12) of integer;
  signal q : rec := ((others => '0'), 0);
  signal z : recs := (others => ((others => '0'), 0));
  signal c : counts := (others => 0);

  procedure follow(signal s : in std_logic; signal n : inout integer) is
  begin
    loop
      wait on s;
      n <= n + 1;
    end loop;
  end procedure;

  procedure follow_part(signal s : in std_logic_vector; signal n : inout integer) is
  begin
    loop
      wait on s;
      n <= n + 1;
    end loop;
  end procedure;
begin
  process (q.a(3)) begin c(1) <= c(1) + 1; end process;
  process (q.a(4 downto 3)) begin c(2) <= c(2) + 1; end process;
  process (z(1).a(3)) begin c(3) <= c(3) + 1; end process;
  process begin wait on q.a(3); c(4) <= c(4) + 1; end process;
  process begin wait until q.a(3) = '1'; c(5) <= c(5) + 1; end process;
  process begin wait on q; if q.a(3)'event then c(6) <= c(6) + 1; end if; end process;
  process begin wait on q'transaction; if q.a(3)'active then c(7) <= c(7) + 1; end if; end process;
  process begin wait on q; if q.a(3)'last_event = 0 ns then c(8) <= c(8) + 1; end if; end process;
  process begin wait for 1 ns; if q.a(3)'delayed(1 ns) = '1' then c(9) <= c(9) + 1; end if; end process;
  process begin wait on q; if q.a(3)'last_value = '1' then c(10) <= c(10) + 1; end if; end process;
  follow(q.a(3), c(11));
  follow_part(q.a(4 downto 3), c(12));

  process
    constant want : counts := (4, 4, 4, 3, 2, 3, 3, 3, 7, 2, 3, 3);
  begin
    wait for 2 ns;
    q.a(3) <= '1';
    z(1).a(3) <= '1';
    wait for 2 ns;
    q.a(5) <= '1';
    q.n <= 8;
    z(0).a(3) <= '1';
    wait for 2 ns;
    q <= ((others => '0'), 8);
    z <= (others => ((others => '0'), 8));
    wait for 2 ns;
    q.n <= 0;
    q.a(0) <= '1';
    z(1).n <= 0;
    wait for 2 ns;
    q.a(3) <= '1';
    z(1).a <= (others => '1');
    wait for 3500 ps;
    for i in c'range loop
      assert c(i) = want(i)
        report "count " & integer'image(i) & " is " & integer'image(c(i)) & ", expected " & integer'image(want(i))
        severity note;
    end loop;
    assert c = want severity failure;
    report "PASS";
    std.env.finish;
  end process;
end architecture;


-- ==== bf_vhdl_record_element_assignment_function ====
-- IEEE 1076-2008 10.6.2.1, 6.4.2.3: a variable assignment whose target is
-- an element of a record variable (`r.cs := '1'`) updates that element
-- alone; the other elements keep their values, here their defaults 'U'
-- (6.4.2.3). The record's subtype is constrained by the function's formals
-- (`t_if(addr(aw - 1 downto 0), ...)`), a fully constrained record, and by
-- its declaration. Found in gate BF P2: the elaborator's constant folding
-- of the call took the element assignment for an assignment of the whole
-- variable (addr "000" instead of "UUU").
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_vhdl_record_element_assignment_function_pkg is
  type t_if is record
    cs    : std_logic;
    addr  : unsigned;
    wdata : std_logic_vector;
  end record;
  type t_c is record
    cs    : std_logic;
    addr  : unsigned(2 downto 0);
    wdata : std_logic_vector(8 downto 0);
  end record;
  function init_cs(aw, dw : natural) return t_if;
  function init_bit(aw, dw : natural) return t_if;
  function init_c return t_c;
end package;

package body bf_vhdl_record_element_assignment_function_pkg is
  function init_cs(aw, dw : natural) return t_if is
    variable r : t_if(addr(aw - 1 downto 0), wdata(dw - 1 downto 0));
  begin
    r.cs := '1';
    return r;
  end function;

  function init_bit(aw, dw : natural) return t_if is
    variable r : t_if(addr(aw - 1 downto 0), wdata(dw - 1 downto 0));
  begin
    r.wdata(0) := '1';
    return r;
  end function;

  function init_c return t_c is
    variable r : t_c;
  begin
    r.cs := '1';
    return r;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_vhdl_record_element_assignment_function_pkg.all;

entity bf_vhdl_record_element_assignment_function is
end entity;

architecture t of bf_vhdl_record_element_assignment_function is
begin
  p : process is
    variable x : t_if(addr(2 downto 0), wdata(8 downto 0));
    variable c : t_c;
  begin
    x := init_cs(3, 9);
    assert x.cs = '1' and to_string(x.addr) = "UUU"
      and to_string(x.wdata) = "UUUUUUUUU"
      report "FAIL cs: " & std_logic'image(x.cs) & " " & to_string(x.addr)
        & " " & to_string(x.wdata) severity failure;
    x := init_bit(3, 9);
    assert x.cs = 'U' and to_string(x.addr) = "UUU"
      and to_string(x.wdata) = "UUUUUUUU1"
      report "FAIL bit: " & std_logic'image(x.cs) & " " & to_string(x.addr)
        & " " & to_string(x.wdata) severity failure;
    c := init_c;
    assert c.cs = '1' and to_string(c.addr) = "UUU"
      and to_string(c.wdata) = "UUUUUUUUU"
      report "FAIL constrained: " & std_logic'image(c.cs) & " "
        & to_string(c.addr) & " " & to_string(c.wdata) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_record_element_run_time_slices ====
-- A slice with run-time bounds of a record's element (IEEE 1076-2008 8.3, 8.5): an array of constrained rows, and an
-- element the record type leaves open in a signal formal, whose range the actual gives (5.3.3).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_record_element_run_time_slices is end entity;
architecture sim of bf_vhdl_record_element_run_time_slices is
  type bytes is array (natural range <>) of std_logic_vector;
  type command is record data : bytes(0 to 7)(7 downto 0); count : natural; end record;
  type stream is record data, user : std_logic_vector; valid : std_logic; end record;
  signal s : stream(data(15 downto 0), user(1 downto 0));
  procedure load(variable c : inout command; constant d : in bytes) is
    constant size : natural := d(d'low)'length / 8;
    variable normalized : bytes(0 to d'length * size - 1)(7 downto 0);
  begin
    for i in normalized'range loop
      normalized(i) := std_logic_vector(to_unsigned(i + 16, 8));
    end loop;
    c.data(0 to normalized'high) := normalized;
    c.data(normalized'length to normalized'length + 1) := (others => x"ee");
    c.count := normalized'length;
    normalized := c.data(1 to normalized'length);
    assert normalized(0) = x"11" and normalized(normalized'high) = x"ee" severity failure;
  end procedure;
  procedure send(signal t : inout stream) is
    variable byte : natural := 0;
  begin
    for b in 0 to 1 loop
      t.data(7 + 8 * byte downto 8 * byte) <= std_logic_vector(to_unsigned(b + 5, 8));
      byte := byte + 1;
    end loop;
    t.user(byte - 1 downto byte - 2) <= "10";
    wait for 1 ns;
    assert t.data = x"0605" and t.user = "10" severity failure;
    assert t.data(7 + 8 * (byte - 1) downto 8 * (byte - 1)) = x"06" severity failure;
  end procedure;
begin
  process
    constant words : bytes(0 to 1)(15 downto 0) := (x"1234", x"5678");
    variable c : command := (data => (others => x"00"), count => 0);
  begin
    load(c, words);
    assert c.count = 4 severity failure;
    assert c.data(0) = x"10" and c.data(3) = x"13" and c.data(4) = x"ee" and c.data(5) = x"ee" severity failure;
    assert c.data(6) = x"00" and c.data(7) = x"00" severity failure;
    send(s);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_record_integer_element_beside_std_logic ====
-- Elements of a record that also holds std_logic elements keep their own
-- types (IEEE 1076-2008 5.3.3): its INTEGER, INTEGER array and NATURAL
-- elements read by constant and computed indices take part in integer
-- arithmetic, and its std_logic_vector slice in a comparison.
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_record_integer_element_beside_std_logic is end;
architecture sim of bf_vhdl_record_integer_element_beside_std_logic is
  type iv is array (natural range <>) of integer;
  type rec is record
    a : integer; b : std_logic_vector(7 downto 0); c : iv(0 to 3); s : std_logic; n : natural;
  end record;
begin
  process
    variable acc : integer := 0;
    variable r : rec := (1, "10010110", (1, 2, 3, 4), '1', 5);
  begin
    for q in 1 to 5 loop
      acc := acc + r.a + r.c(q mod 4) + r.c(2) + r.n;
      r.c(q mod 4) := acc mod 100;
      if r.b(3 downto 0) = "0110" and r.s = '1' then
        r.n := r.n + 1;
      end if;
    end loop;
    assert acc = 139 and r.n = 10 and r.c(1) = 39
      report "acc=" & integer'image(acc) & " n=" & integer'image(r.n) & " c1=" & integer'image(r.c(1))
      severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== bf_vhdl_record_nine_valued_default ====
-- IEEE 1076-2008 6.4.2.3, 5.6.2: a variable without an initial value has
-- its type's default: each record element its own (an integer's left bound,
-- a STD_ULOGIC vector's 'U' elements, a STRING's NULs, a BOOLEAN's FALSE),
-- also in an array of records, a nested record and a protected type's
-- private variable.
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_record_nine_valued_default_pkg is
  type elem_t is record
    n    : natural;
    name : string(1 to 2);
    data : std_logic_vector(3 downto 0);
    bit1 : std_logic;
    ok   : boolean;
    i    : integer range -5 to 5;
  end record;
  type elem_arr is array (0 to 2) of elem_t;
  type outer_t is record
    inner : elem_t;
    count : integer range 3 to 9;
  end record;
  type store_t is protected
    procedure put(index : natural; value : elem_t);
    impure function get(index : natural) return elem_t;
  end protected;
end package;

package body bf_vhdl_record_nine_valued_default_pkg is
  type store_t is protected body
    variable items : elem_arr;
    procedure put(index : natural; value : elem_t) is
    begin
      items(index) := value;
    end procedure;
    impure function get(index : natural) return elem_t is
    begin
      return items(index);
    end function;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_record_nine_valued_default_pkg.all;

entity bf_vhdl_record_nine_valued_default is
end entity;

architecture sim of bf_vhdl_record_nine_valued_default is
  shared variable store : store_t;

  procedure check_default(e : elem_t; label_text : string) is
  begin
    assert e.n = 0 report label_text & ".n" severity failure;
    assert e.name = (1 to 2 => nul) report label_text & ".name" severity failure;
    assert e.data = "UUUU" report label_text & ".data" severity failure;
    assert e.bit1 = 'U' report label_text & ".bit1" severity failure;
    assert not e.ok report label_text & ".ok" severity failure;
    assert e.i = -5 report label_text & ".i" severity failure;
  end procedure;
begin
  process
    variable arr : elem_arr;
    variable one : elem_t;
    variable outer : outer_t;
    variable e : elem_t;
  begin
    check_default(arr(2), "arr(2)");
    check_default(one, "one");
    check_default(outer.inner, "outer.inner");
    assert outer.count = 3 report "outer.count" severity failure;
    check_default(store.get(1), "store.get(1)");
    e.n := 7;
    e.data := x"A";
    store.put(1, e);
    e := store.get(1);
    assert e.n = 7 and e.data = x"A" and e.bit1 = 'U' report "store round trip" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m43_record_element_constraint_lexical_steps ====
-- IEEE 1076-2019 15.4.3, 5.3.3, 16.2.3: f and \F\ are two record elements,
-- and a record constraint addresses each by its own identifier, so
-- v.f'LENGTH is 2 and v.\F\'LENGTH is 5 where elaboration evaluates them
-- (an array bound, an if-generate condition, 14.4.2) and in a process.
-- Vivado xsim 2025.2.1 prints w_f=2 w_x=5 gf=true gx=true.
entity m43_record_element_constraint_lexical_steps is
end entity;

architecture sim of m43_record_element_constraint_lexical_steps is
  type vec is array (natural range <>) of bit;
  type vrec is record
    f : vec;
    \F\ : vec;
  end record;
  subtype vrec_c is vrec(f(0 to 1), \F\(0 to 4));
  signal v : vrec_c;
  signal w_f : bit_vector(1 to v.f'length);
  signal w_x : bit_vector(1 to v.\F\'length);
  signal gf, gx : boolean := false;
begin
  g1 : if v.f'length = 2 generate
    gf <= true;
  end generate;
  g2 : if v.\F\'length = 5 generate
    gx <= true;
  end generate;
  process
  begin
    wait for 1 ns;
    assert w_f'length = 2 report "FAIL: bound v.f'length" severity failure;
    assert w_x'length = 5 report "FAIL: bound v.\F\'length" severity failure;
    assert gf report "FAIL: generate v.f'length" severity failure;
    assert gx report "FAIL: generate v.\F\'length" severity failure;
    assert v.f'length = 2 and v.\F\'length = 5
      report "FAIL: process 'length" severity failure;
    report "w_f=" & integer'image(w_f'length) & " w_x="
      & integer'image(w_x'length) & " gf=" & boolean'image(gf)
      & " gx=" & boolean'image(gx);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_record_array_member_dynamic_index_20261013 ====
-- IEEE 1076-2008 5.3.2.1 and 8.4: grouped multidimensional indexing of an
-- array-valued record element preserves its containing record fields.
entity record_array_member_dynamic_index is
end entity;

architecture sim of record_array_member_dynamic_index is
  type pair is array (1 to 2) of bit;
  type grid is array (integer range <>, boolean range <>) of pair;
  subtype small_grid is grid(1 to 3, false to true);
  type holder is record
    cells : small_grid;
    flag : bit;
  end record;
begin
  process
    variable h : holder;
    variable row_index : integer := 2;
    variable k : pair := "10";
    variable failures : natural := 0;
  begin
    h.flag := '1';
    h.cells(row_index, false) := k;
    if h.cells(2, false) /= k or h.flag /= '1' then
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


-- ==== vhdl_record_basic_extended_elements_20261128 ====
-- IEEE 1076-2019 15.4.3: an extended identifier is distinct from every
-- basic identifier, so the record elements f and \F\ are two elements
-- (5.3.3) and a suffix or element-name choice selects the element whose
-- identifier it writes (8.3, 9.3.3.2): r.f selects f, r.\F\ selects \F\.
-- The selections are read as port actuals and formals' targets, signal
-- and variable reads and writes, aggregate choices, a member of a function
-- result, a record constraint naming each element (5.3.3) and 'LENGTH of
-- each constrained element. Vivado xsim 2025.2.1 passes every check.
entity vhdl_record_basic_extended_elements_sub is
  port (a : in integer; b : out integer);
end entity;
architecture rtl of vhdl_record_basic_extended_elements_sub is
begin
  b <= a + 1;
end architecture;

entity vhdl_record_basic_extended_elements_20261128 is
end entity;

architecture sim of vhdl_record_basic_extended_elements_20261128 is
  type rec is record
    f : integer;
    \F\ : integer;
    g : integer;
  end record;
  type vec is array (natural range <>) of bit;
  type vrec is record
    f : vec;
    \F\ : vec;
  end record;
  subtype vrec_c is vrec(f(0 to 1), \F\(0 to 4));
  function make (x : integer) return rec is
  begin
    return (f => x, \F\ => 10 * x, g => 0);
  end function;
  signal r : rec := (f => 1, \F\ => 7, g => 2);
  signal o : rec;
begin
  u1 : entity work.vhdl_record_basic_extended_elements_sub
    port map (a => r.f, b => o.g);
  u2 : entity work.vhdl_record_basic_extended_elements_sub
    port map (a => r.\F\, b => o.\F\);
  process
    variable v : rec;
    variable w : vrec_c;
  begin
    wait for 1 ns;
    v := r;
    v.g := r.f + r.\F\;
    assert o.g = 2 report "FAIL: o.g" severity failure;
    assert o.\F\ = 8 report "FAIL: o.\F\" severity failure;
    assert v.g = 8 report "FAIL: v.g" severity failure;
    assert v.f = 1 and v.\F\ = 7 report "FAIL: v copy" severity failure;
    v.\F\ := 30;
    assert v.f = 1 and v.\F\ = 30 report "FAIL: v.\F\ write" severity failure;
    v := (\F\ => 5, others => 0);
    assert v.f = 0 and v.\F\ = 5 and v.g = 0 report "FAIL: choice \F\" severity failure;
    v := (f => 4, \F\ => 6, g => 9);
    assert v.f = 4 and v.\F\ = 6 and v.g = 9 report "FAIL: choices" severity failure;
    assert make(3).f = 3 report "FAIL: make(3).f" severity failure;
    assert make(3).\F\ = 30 report "FAIL: make(3).\F\" severity failure;
    assert w.f'length = 2 report "FAIL: w.f'length" severity failure;
    assert w.\F\'length = 5 report "FAIL: w.\F\'length" severity failure;
    report "o.g=" & integer'image(o.g) & " o.F=" & integer'image(o.\F\)
      & " v.g=" & integer'image(v.g);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_record_defaults_and_resolution ====
-- IEEE 1076-2008 6.4.2.3: a record signal's STD_LOGIC_VECTOR element
-- starts at 'U'; 4.6: a resolution function takes an unconstrained array
-- of the resolved type; 9.3.5, 6.5.7.1: a port actual qualified by a
-- subtype of the formal's type.
library ieee;
use ieee.std_logic_1164.all;

entity record_defaults_leaf is
  port (value : in bit_vector(3 downto 0); copy : out bit_vector(3 downto 0));
end entity;

architecture rtl of record_defaults_leaf is
begin
  copy <= value;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity record_defaults_and_resolution is
end entity;

architecture sim of record_defaults_and_resolution is
  type mode_t is (idle, busy);
  type payload_t is record
    lane : std_logic_vector(3 downto 0);
    mode : mode_t;
  end record;
  type bits is array (natural range <>) of bit;
  function wired_or(values : bits) return bit is
    variable result : bit := '0';
  begin
    for i in values'range loop
      result := result or values(i);
    end loop;
    return result;
  end function;
  subtype or_bit is wired_or bit;
  subtype nibble_t is bit_vector(3 downto 0);
  signal payload : payload_t;
  signal combined : or_bit;
  signal copy : bit_vector(3 downto 0);
begin
  combined <= '1';
  combined <= '0';
  leaf : entity work.record_defaults_leaf
    port map (value => nibble_t'(0 => '1', others => '0'), copy => copy);

  check : process
    variable failures : natural := 0;
  begin
    if payload.lane /= "UUUU" or payload.mode /= idle then
      failures := failures + 1;
    end if;
    wait for 1 ns;
    if combined /= '1' then
      failures := failures + 1;
    end if;
    if copy /= "0001" then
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


-- ==== vhdl_record_element_collision_aggregates_20261128 ====
-- IEEE 1076-2019 15.4.3, 9.3.3.2: an element choice of a record aggregate
-- names the element whose identifier it writes, so f and \F\ (5.3.3; here
-- f : integer, \F\ : a 5-element std_logic_vector) take the values of
-- their own choices: named, positional, others (with the remaining
-- elements of one type), nested, and as the initializers of constants a
-- package and an architecture declare, which elaboration evaluates
-- (14.4.2) and whose elements here give array bounds and generate
-- conditions. One assertion per form. Vivado xsim 2025.2.1 passes every
-- check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_aggregates_pkg is
  type inner_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
  type rec_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
    q : inner_t;
  end record;
  type two_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
    g : integer;
  end record;
  type three_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
    h : std_logic_vector(0 to 4);
  end record;
  constant pc : rec_t := (\F\ => "10011", f => 6, q => (\F\ => "00110", f => 3));
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_aggregates_pkg.all;

entity vhdl_record_element_collision_aggregates_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_aggregates_20261128 is
  constant k2 : two_t := (\F\ => "10101", others => 4);
  constant k3 : three_t := (f => 2, others => "01100");
  constant kp : rec_t := (7, "11001", (8, "00010"));
  signal w_pc : bit_vector(1 to pc.f);
  signal w_q : bit_vector(1 to pc.q.f);
  signal w_k2 : bit_vector(1 to k2.f);
  signal w_kp : bit_vector(1 to kp.q.f);
  signal gen_f, gen_ff : integer := 0;
begin
  g_f : if pc.f = 6 generate
    gen_f <= 1;
  end generate;
  g_ff : if pc.\F\ = "10011" and kp.\F\ = "11001" generate
    gen_ff <= 1;
  end generate;
  process
    variable v : rec_t;
    variable t2 : two_t;
    variable t3 : three_t;
  begin
    wait for 1 ns;
    -- named
    v := (\F\ => "11000", f => 1, q => (f => 2, \F\ => "00011"));
    assert v.f = 1 report "FAIL: named v.f" severity failure;
    assert v.\F\ = "11000" report "FAIL: named v.\F\" severity failure;
    assert v.q.f = 2 report "FAIL: nested named v.q.f" severity failure;
    assert v.q.\F\ = "00011" report "FAIL: nested named v.q.\F\" severity failure;
    -- positional
    v := (5, "01110", (6, "10001"));
    assert v.f = 5 report "FAIL: positional v.f" severity failure;
    assert v.\F\ = "01110" report "FAIL: positional v.\F\" severity failure;
    assert v.q.\F\ = "10001" report "FAIL: nested positional v.q.\F\" severity failure;
    -- others
    t2 := (\F\ => "00101", others => 8);
    assert t2.f = 8 and t2.g = 8 report "FAIL: others t2.f/g" severity failure;
    assert t2.\F\ = "00101" report "FAIL: others t2.\F\" severity failure;
    t3 := (f => 9, others => "10010");
    assert t3.f = 9 report "FAIL: others t3.f" severity failure;
    assert t3.\F\ = "10010" and t3.h = "10010" report "FAIL: others t3.\F\/h" severity failure;
    -- constants evaluated at elaboration
    assert pc.f = 6 report "FAIL: package constant pc.f" severity failure;
    assert pc.\F\ = "10011" report "FAIL: package constant pc.\F\" severity failure;
    assert pc.q.\F\ = "00110" report "FAIL: package constant pc.q.\F\" severity failure;
    assert k2.f = 4 and k2.g = 4 report "FAIL: constant k2 others" severity failure;
    assert k2.\F\ = "10101" report "FAIL: constant k2.\F\" severity failure;
    assert k3.f = 2 report "FAIL: constant k3.f" severity failure;
    assert k3.\F\ = "01100" and k3.h = "01100" report "FAIL: constant k3.\F\" severity failure;
    assert kp.f = 7 report "FAIL: positional constant kp.f" severity failure;
    assert kp.\F\ = "11001" report "FAIL: positional constant kp.\F\" severity failure;
    assert w_pc'length = 6 report "FAIL: bound pc.f" severity failure;
    assert w_q'length = 3 report "FAIL: bound pc.q.f" severity failure;
    assert w_k2'length = 4 report "FAIL: bound k2.f" severity failure;
    assert w_kp'length = 8 report "FAIL: bound kp.q.f" severity failure;
    assert gen_f = 1 report "FAIL: generate pc.f" severity failure;
    assert gen_ff = 1 report "FAIL: generate pc.\F\" severity failure;
    report "pc.f=" & integer'image(pc.f) & " pc.F=" & to_string(pc.\F\)
      & " k2.F=" & to_string(k2.\F\) & " kp.F=" & to_string(kp.\F\);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_record_element_collision_binding_20261128 ====
-- IEEE 1076-2019 15.4.3, 6.5.7.1, 7.3.2: in the port map of a binding
-- indication the formal part `i.\F\` names the element \F\ of the
-- entity's record port i and `i.f` the element f (f : integer, \F\ : a
-- 5-element std_logic_vector); the actuals are the component's local
-- ports, whole (co) or by element (ci.\F\). The binding indications are
-- those of a configuration specification (u4) and of a component
-- configuration of a configuration declaration (u5, 3.4.3). The leaf
-- adds 1 to f and inverts \F\. One assertion per form. Expected values
-- from the LRM: Vivado xsim 2025.2.1 rejects the partial association of
-- a component port in a binding indication as unsupported (VRFC 10-1223);
-- not verified on a commercial simulator.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_binding_pkg is
  type rec_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_binding_pkg.all;

entity vhdl_record_element_collision_binding_leaf is
  port (i : in rec_t; o : out rec_t);
end entity;

architecture rtl of vhdl_record_element_collision_binding_leaf is
begin
  o.f <= i.f + 1;
  o.\F\ <= not i.\F\;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_binding_pkg.all;

entity vhdl_record_element_collision_binding_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_binding_20261128 is
  component leaf_c is
    port (ci : in rec_t; co : out rec_t);
  end component;
  for u4 : leaf_c use entity work.vhdl_record_element_collision_binding_leaf(rtl)
    port map (i.\F\ => ci.\F\, i.f => ci.f, o.f => co.f, o.\F\ => co.\F\);
  signal s4 : rec_t := (f => 10, \F\ => "11000");
  signal s5 : rec_t := (f => 20, \F\ => "10100");
  signal r4, r5 : rec_t;
begin
  u4 : leaf_c
    port map (ci => s4, co => r4);
  u5 : leaf_c
    port map (ci => s5, co => r5);
  process
  begin
    wait for 1 ns;
    assert r4.f = 11 report "FAIL: specification binding o.f" severity failure;
    assert r4.\F\ = "00111" report "FAIL: specification binding o.\F\" severity failure;
    assert r5.f = 21 report "FAIL: configuration binding o.f" severity failure;
    assert r5.\F\ = "01011" report "FAIL: configuration binding o.\F\" severity failure;
    report "r4=" & integer'image(r4.f) & "/" & to_string(r4.\F\)
      & " r5=" & integer'image(r5.f) & "/" & to_string(r5.\F\);
    report "PASS";
    wait;
  end process;
end architecture;

configuration vhdl_record_element_collision_binding_20261128_cfg of
    vhdl_record_element_collision_binding_20261128 is
  for sim
    for u5 : leaf_c
      use entity work.vhdl_record_element_collision_binding_leaf(rtl)
        port map (i.f => ci.f, i.\F\ => ci.\F\, o => co);
    end for;
  end for;
end configuration;


-- ==== vhdl_record_element_collision_constraints_20261128 ====
-- IEEE 1076-2019 15.4.3, 5.3.3: a record constraint names each element it
-- constrains by its identifier, so in rec_t(f(0 to 1), \F\(1 to 5)) the
-- element f (a bit_vector) gets the index range 0 to 1 and \F\ (a
-- std_logic_vector) 1 to 5. Objects of the constrained subtype, a port of
-- the unconstrained type whose element ranges come from its actual
-- (6.5.6.3), and an element-constrained subtype of a record with an
-- unconstrained element (rec_t(\F\(0 to 2)) of a partly constrained
-- record) keep each element's own range. One assertion per form. Vivado
-- xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_constraints_pkg is
  type rec_t is record
    f : bit_vector;
    \F\ : std_logic_vector;
  end record;
  subtype rec_c is rec_t(f(0 to 1), \F\(1 to 5));
  type part_t is record
    f : integer;
    \F\ : std_logic_vector;
  end record;
  subtype part_c is part_t(\F\(0 to 2));
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_constraints_pkg.all;

entity vhdl_record_element_collision_constraints_sub is
  port (p : in rec_t; len_f, len_ff, left_ff : out integer);
end entity;

architecture rtl of vhdl_record_element_collision_constraints_sub is
begin
  len_f <= p.f'length;
  len_ff <= p.\F\'length;
  left_ff <= p.\F\'left;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_constraints_pkg.all;

entity vhdl_record_element_collision_constraints_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_constraints_20261128 is
  signal s : rec_c := (f => "10", \F\ => "01101");
  signal pl_f, pl_ff, pl_left : integer;
begin
  u : entity work.vhdl_record_element_collision_constraints_sub
    port map (p => s, len_f => pl_f, len_ff => pl_ff, left_ff => pl_left);
  process
    variable v : rec_c;
    variable w : part_c;
  begin
    wait for 1 ns;
    assert v.f'length = 2 report "FAIL: v.f'length" severity failure;
    assert v.\F\'length = 5 report "FAIL: v.\F\'length" severity failure;
    assert v.f'right = 1 report "FAIL: v.f'right" severity failure;
    assert v.\F\'right = 5 report "FAIL: v.\F\'right" severity failure;
    assert s.\F\(5) = '1' and s.\F\(1) = '0' report "FAIL: s.\F\ index" severity failure;
    assert s.f(0) = '1' report "FAIL: s.f index" severity failure;
    assert pl_f = 2 report "FAIL: port p.f'length" severity failure;
    assert pl_ff = 5 report "FAIL: port p.\F\'length" severity failure;
    assert pl_left = 1 report "FAIL: port p.\F\'left" severity failure;
    w.f := 42;
    w.\F\ := "101";
    assert w.\F\'length = 3 report "FAIL: part w.\F\'length" severity failure;
    assert w.f = 42 report "FAIL: part w.f" severity failure;
    report "v=" & integer'image(v.f'length) & "/" & integer'image(v.\F\'length)
      & " port=" & integer'image(pl_f) & "/" & integer'image(pl_ff) & "/"
      & integer'image(pl_left);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_record_element_collision_generics_20261128 ====
-- IEEE 1076-2019 15.4.3, 8.3, 11.8: a generic of a record type with the
-- elements f and \F\ (f : integer, \F\ : a 5-element std_logic_vector);
-- the conditions of generate statements and a port's array bound select
-- each element by the identifier written. Two instances with swapped
-- truth values tell the elements apart. One assertion per form. Vivado
-- xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_generics_pkg is
  type rec_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_generics_pkg.all;

entity vhdl_record_element_collision_generics_sub is
  generic (gr : rec_t);
  port (o_f, o_ff, o_w : out integer);
end entity;

architecture rtl of vhdl_record_element_collision_generics_sub is
  signal w : bit_vector(0 to gr.f);
begin
  a : if gr.f = 3 generate
    o_f <= 1;
  else generate
    o_f <= 0;
  end generate;
  b : if gr.\F\ = "10100" generate
    o_ff <= 1;
  else generate
    o_ff <= 0;
  end generate;
  o_w <= w'length;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_generics_pkg.all;

entity vhdl_record_element_collision_generics_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_generics_20261128 is
  signal f1, ff1, w1, f2, ff2, w2 : integer;
begin
  u1 : entity work.vhdl_record_element_collision_generics_sub
    generic map (gr => (f => 3, \F\ => "00000"))
    port map (o_f => f1, o_ff => ff1, o_w => w1);
  u2 : entity work.vhdl_record_element_collision_generics_sub
    generic map (gr => (\F\ => "10100", f => 0))
    port map (o_f => f2, o_ff => ff2, o_w => w2);
  process
  begin
    wait for 1 ns;
    assert f1 = 1 report "FAIL: u1 generate gr.f" severity failure;
    assert ff1 = 0 report "FAIL: u1 generate gr.\F\" severity failure;
    assert w1 = 4 report "FAIL: u1 bound gr.f" severity failure;
    assert f2 = 0 report "FAIL: u2 generate gr.f" severity failure;
    assert ff2 = 1 report "FAIL: u2 generate gr.\F\" severity failure;
    assert w2 = 1 report "FAIL: u2 bound gr.f" severity failure;
    report "u1=" & integer'image(f1) & integer'image(ff1) & integer'image(w1)
      & " u2=" & integer'image(f2) & integer'image(ff2) & integer'image(w2);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_record_element_collision_objects_20261128 ====
-- IEEE 1076-2019 15.4.3: an extended identifier is distinct from every
-- basic identifier, so the record elements f and \F\ are two elements
-- (5.3.3), here of different types and widths (f : integer, \F\ : a
-- 5-element std_logic_vector). A suffix selects the element whose
-- identifier it writes (8.3): selected reads and writes of a signal, a
-- variable and a constant, a nested record (r.q.\F\), a function result
-- (make(x).\F\), an access value (p.all.\F\ and the implicit dereference
-- p.\F\), an object of a record array's 'ELEMENT subtype (16.2.3), and
-- 'IMAGE / TO_STRING of each element (16.2.2, 5.7). One assertion per
-- form. Vivado xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

entity vhdl_record_element_collision_objects_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_objects_20261128 is
  type inner_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
  type rec_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
    q : inner_t;
  end record;
  type rec_ptr is access rec_t;
  type rec_arr is array (0 to 1) of rec_t;
  constant c : rec_t := (f => 11, \F\ => "10110", q => (f => 22, \F\ => "01001"));
  signal s : rec_t := (f => 3, \F\ => "00111", q => (f => 4, \F\ => "11000"));
  signal ra : rec_arr;
  function make (x : integer) return rec_t is
  begin
    return (f => x, \F\ => "10101", q => (f => x + 1, \F\ => "00001"));
  end function;
begin
  process
    variable v : rec_t;
    variable p : rec_ptr;
    variable el : ra'element;
    variable bit_e : s.\F\'element;
  begin
    -- signal: selected read
    assert s.f = 3 report "FAIL: signal read s.f" severity failure;
    assert s.\F\ = "00111" report "FAIL: signal read s.\F\" severity failure;
    -- signal: selected write
    s.f <= 9;
    s.\F\ <= "11111";
    s.q.\F\ <= "10000";
    s.q.f <= 44;
    wait for 1 ns;
    assert s.f = 9 report "FAIL: signal write s.f" severity failure;
    assert s.\F\ = "11111" report "FAIL: signal write s.\F\" severity failure;
    assert s.q.f = 44 report "FAIL: nested signal write s.q.f" severity failure;
    assert s.q.\F\ = "10000" report "FAIL: nested signal write s.q.\F\" severity failure;
    -- variable: selected read and write
    v := s;
    assert v.f = 9 report "FAIL: variable read v.f" severity failure;
    assert v.\F\ = "11111" report "FAIL: variable read v.\F\" severity failure;
    v.f := 5;
    v.\F\ := "01010";
    assert v.f = 5 report "FAIL: variable write v.f" severity failure;
    assert v.\F\ = "01010" report "FAIL: variable write v.\F\" severity failure;
    v.q.\F\ := "11100";
    v.q.f := 66;
    assert v.q.f = 66 report "FAIL: nested variable write v.q.f" severity failure;
    assert v.q.\F\ = "11100" report "FAIL: nested variable write v.q.\F\" severity failure;
    -- constant: selected read, nested
    assert c.f = 11 report "FAIL: constant read c.f" severity failure;
    assert c.\F\ = "10110" report "FAIL: constant read c.\F\" severity failure;
    assert c.q.f = 22 report "FAIL: nested constant read c.q.f" severity failure;
    assert c.q.\F\ = "01001" report "FAIL: nested constant read c.q.\F\" severity failure;
    -- function result
    assert make(7).f = 7 report "FAIL: make(7).f" severity failure;
    assert make(7).\F\ = "10101" report "FAIL: make(7).\F\" severity failure;
    assert make(7).q.\F\ = "00001" report "FAIL: make(7).q.\F\" severity failure;
    assert make(7).q.f = 8 report "FAIL: make(7).q.f" severity failure;
    -- access value
    p := new rec_t'(c);
    assert p.all.f = 11 report "FAIL: p.all.f" severity failure;
    assert p.all.\F\ = "10110" report "FAIL: p.all.\F\" severity failure;
    p.\F\ := "00011";
    p.all.f := 12;
    assert p.all.\F\ = "00011" report "FAIL: p.\F\ write" severity failure;
    assert p.f = 12 report "FAIL: p.all.f write" severity failure;
    assert p.all.q.\F\ = "01001" report "FAIL: p.all.q.\F\" severity failure;
    -- 'ELEMENT
    el := c;
    assert el.f = 11 report "FAIL: 'element el.f" severity failure;
    assert el.\F\ = "10110" report "FAIL: 'element el.\F\" severity failure;
    assert el.\F\'length = 5 report "FAIL: 'element el.\F\'length" severity failure;
    bit_e := s.\F\(2);
    assert bit_e = '1' report "FAIL: s.\F\'element" severity failure;
    -- 'IMAGE / TO_STRING
    assert integer'image(s.f) = "9" report "FAIL: integer'image(s.f)" severity failure;
    assert to_string(s.\F\) = "11111" report "FAIL: to_string(s.\F\)" severity failure;
    assert integer'image(c.q.f) = "22" report "FAIL: integer'image(c.q.f)" severity failure;
    assert to_string(c.q.\F\) = "01001" report "FAIL: to_string(c.q.\F\)" severity failure;
    report "s.f=" & integer'image(s.f) & " s.F=" & to_string(s.\F\)
      & " c.q.F=" & to_string(c.q.\F\);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_record_element_collision_ports_20261128 ====
-- IEEE 1076-2019 15.4.3, 6.5.7.1: the formal part `p.\F\` of an individual
-- association names the element \F\ of the record port p, `p.f` the
-- element f (f : integer, \F\ : a 5-element std_logic_vector). The ports
-- are associated as whole records and by subelement groups in an entity
-- instantiation, a component instantiation and a block header (11.2);
-- the binding indication of a configuration specification is
-- vhdl_record_element_collision_binding_20261128. The leaf adds 1 to f
-- and inverts \F\. One assertion per form. Vivado xsim 2025.2.1 passes
-- every check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_record_element_collision_ports_pkg is
  type rec_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 4);
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_ports_pkg.all;

entity vhdl_record_element_collision_ports_leaf is
  port (i : in rec_t; o : out rec_t);
end entity;

architecture rtl of vhdl_record_element_collision_ports_leaf is
begin
  o.f <= i.f + 1;
  o.\F\ <= not i.\F\;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_record_element_collision_ports_pkg.all;

entity vhdl_record_element_collision_ports_20261128 is
end entity;

architecture sim of vhdl_record_element_collision_ports_20261128 is
  component vhdl_record_element_collision_ports_leaf is
    port (i : in rec_t; o : out rec_t);
  end component;
  signal s : rec_t := (f => 10, \F\ => "11000");
  signal r1 : rec_t;
  signal a_f, b_f, c_f, d_f, x_f, y_f : integer := 0;
  signal a_ff, b_ff, c_ff, d_ff, x_ff, y_ff : std_logic_vector(0 to 4) := "00000";
begin
  a_f <= 20;
  a_ff <= "10100";
  c_f <= 30;
  c_ff <= "01110";
  x_f <= 40;
  x_ff <= "00011";
  -- whole records
  u1 : entity work.vhdl_record_element_collision_ports_leaf
    port map (i => s, o => r1);
  -- subelement groups, entity instantiation
  u2 : entity work.vhdl_record_element_collision_ports_leaf
    port map (i.\F\ => a_ff, i.f => a_f, o.f => b_f, o.\F\ => b_ff);
  -- subelement groups, component instantiation (default binding)
  u3 : vhdl_record_element_collision_ports_leaf
    port map (i.f => c_f, i.\F\ => c_ff, o.\F\ => d_ff, o.f => d_f);
  -- subelement groups, block header
  blk : block
    port (bi : in rec_t; bo : out rec_t);
    port map (bi.\F\ => x_ff, bi.f => x_f, bo.f => y_f, bo.\F\ => y_ff);
  begin
    bo.f <= bi.f * 2;
    bo.\F\ <= bi.\F\(1 to 4) & '1';
  end block;
  process
  begin
    wait for 1 ns;
    assert r1.f = 11 report "FAIL: whole record r1.f" severity failure;
    assert r1.\F\ = "00111" report "FAIL: whole record r1.\F\" severity failure;
    assert b_f = 21 report "FAIL: entity group o.f" severity failure;
    assert b_ff = "01011" report "FAIL: entity group o.\F\" severity failure;
    assert d_f = 31 report "FAIL: component group o.f" severity failure;
    assert d_ff = "10001" report "FAIL: component group o.\F\" severity failure;
    assert y_f = 80 report "FAIL: block group bo.f" severity failure;
    assert y_ff = "00111" report "FAIL: block group bo.\F\" severity failure;
    report "r1=" & integer'image(r1.f) & "/" & to_string(r1.\F\)
      & " b=" & integer'image(b_f) & "/" & to_string(b_ff)
      & " d=" & integer'image(d_f) & "/" & to_string(d_ff)
      & " y=" & integer'image(y_f) & "/" & to_string(y_ff);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_record_standard_scalar_element_subtypes ====
-- IEEE 1076-2008 5.2.2, 5.2.5, 5.3.3, 16.2.2, 16.2.3: a record element of
-- type REAL or of the STANDARD enumeration SEVERITY_LEVEL has that scalar
-- subtype (no index range); its 'SUBTYPE has the bounds of the type, so
-- R.X'SUBTYPE'HIGH = REAL'HIGH and R.S'SUBTYPE'HIGH = FAILURE. Vivado xsim
-- 2025.2.1 prints the same reports.
package vhdl_record_standard_scalar_element_subtypes_pkg is
    type rec is record
        x : real;
        s : severity_level;
    end record;
end package;

use work.vhdl_record_standard_scalar_element_subtypes_pkg.all;

entity vhdl_record_standard_scalar_element_subtypes is
end entity;

architecture test of vhdl_record_standard_scalar_element_subtypes is
begin
    process
        variable r : rec := (2.5, warning);
        variable y : r.x'subtype;
        variable z : r.s'subtype;
    begin
        y := r.x * 3.0;
        z := r.s;
        report "y = " & real'image(y) & ", z = " & severity_level'image(z);
        report "r.s'subtype'high = " & severity_level'image(r.s'subtype'high);
        report "r.s'subtype'low = " & severity_level'image(r.s'subtype'low);
        assert r.x'subtype'high = real'high severity failure;
        assert r.x'subtype'low = real'low severity failure;
        assert r.s'subtype'high = failure severity failure;
        assert y = 7.5 and z = warning severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_records_arrays_and_values ====
-- IEEE 1076-2008 8.4: an element of a two-dimensional array whose elements
-- are arrays, also as a record element selected by constant indices;
-- 6.4.2.2: elements of record constants; 16.2.2: 'VALUE of integer and
-- enumeration types; 10.6.2: assignment to an element of a STRING
-- variable.
entity records_arrays_and_values is
end entity;

architecture sim of records_arrays_and_values is
  type color is (red, green, blue);
  type pair is array (1 to 2) of bit;
  type grid is array (integer range <>, boolean range <>) of pair;
  subtype small_grid is grid(1 to 3, false to true);
  type holder is record
    flag : bit;
    cells : small_grid;
  end record;
  type point is record
    x : integer;
    y : integer;
  end record;
  constant origin : point := (3, 4);
begin
  process
    variable g : small_grid;
    variable h : holder;
    constant k : pair := "10";
    variable based : string(1 to 5) := "  -31";
    variable grouped : string(1 to 5) := "1000 ";
    variable shade : string(1 to 6) := " Blue ";
    variable truth : string(1 to 4) := "TRUE";
    variable word : string(1 to 3) := "abc";
    variable reversed : string(3 downto 1) := "xyz";
    variable failures : natural := 0;
  begin
    g(2, true) := k;
    if g(2, true) /= k then
      failures := failures + 1;
    end if;
    h.cells(1, false) := k;
    if h.cells(1, false) /= k then
      failures := failures + 1;
    end if;
    if origin.x /= 3 or origin.y /= 4 then
      failures := failures + 1;
    end if;
    if integer'value(based) /= -31 or integer'value(grouped) /= 1000 then
      failures := failures + 1;
    end if;
    if color'value(shade) /= blue or boolean'value(truth) /= true then
      failures := failures + 1;
    end if;
    word(2) := 'Q';
    reversed(1) := 'K';
    if word /= "aQc" or reversed /= "xyK" then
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


-- ==== bf_vhdl_recursive_signal_param_wait ====
-- IEEE 1076-2008 4.2.2.3, 10.2: a recursive procedure passes its signal
-- parameter on to its own recursive call, which waits on it: each
-- activation's signal parameter denotes the same actual signal.
entity bf_vhdl_recursive_signal_param_wait is
end entity;

architecture sim of bf_vhdl_recursive_signal_param_wait is
  signal clk : bit := '0';
  signal done : boolean := false;
  procedure recw(signal c : in bit; variable l : inout integer; n : integer) is
    variable t : integer := 0;
  begin
    l := l * 10 + n;
    if n > 0 then
      wait until c = '1';
      recw(c, t, n - 1);
      l := l * 100 + t;
    end if;
  end procedure;
begin
  clk <= not clk after 5 ns when not done;
  process
    variable q : integer := 0;
    variable total : integer := 0;
  begin
    for i in 1 to 6 loop
      recw(clk, q, i mod 3);
      wait until clk = '1';
      total := total + q;
      q := 0;
    end loop;
    if total = 800 and now = 115 ns then
      report "PASS";
    else
      report "FAIL total=" & integer'image(total) & " now=" & time'image(now);
    end if;
    done <= true;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_recursive_swap_wide_in ====
-- IEEE 1076-2008 4.2.2.1, 14.6: a recursive call that passes its own array
-- parameters in swapped order (`f(b, a)` inside f): every actual is the
-- value at the call, so the swap holds (audit r23 P1: both formals ended up
-- holding b); the integer form for comparison.
package bf_vhdl_recursive_swap_wide_in_pkg is
  type iv is array (0 to 9) of integer;
  function sum(a : iv) return integer;
  procedure rswap(a, b : in iv; n : natural; r : inout iv);
  function fsw(a, b : iv; n : natural) return integer;
  function fsn(a, b : integer; n : natural) return integer;
end package;

package body bf_vhdl_recursive_swap_wide_in_pkg is
  function sum(a : iv) return integer is
    variable s : integer := 0;
  begin
    for i in a'range loop s := s + a(i) * (i + 1); end loop;
    return s;
  end;
  procedure rswap(a, b : in iv; n : natural; r : inout iv) is
  begin
    if n = 0 then
      for i in r'range loop r(i) := a(i) - 2 * b(i); end loop;
    else
      rswap(b, a, n - 1, r);
    end if;
  end;
  function fsw(a, b : iv; n : natural) return integer is
  begin
    if n = 0 then return sum(a) - 3 * sum(b); end if;
    return fsw(b, a, n - 1);
  end;
  function fsn(a, b : integer; n : natural) return integer is
  begin
    if n = 0 then return a - 3 * b; end if;
    return fsn(b, a, n - 1);
  end;
end package body;

use work.bf_vhdl_recursive_swap_wide_in_pkg.all;

entity bf_vhdl_recursive_swap_wide_in is
end entity;

architecture sim of bf_vhdl_recursive_swap_wide_in is
begin
  process
    variable v : iv := (1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
    variable w : iv := (others => 3);
    variable v2 : iv;
  begin
    rswap(v, w, 3, v2);
    assert sum(v2) = -605 report "rswap3 " & integer'image(sum(v2)) severity failure;
    rswap(v, w, 4, v2);
    assert sum(v2) = 55 report "rswap4 " & integer'image(sum(v2)) severity failure;
    assert fsw(v, w, 3) = -990 report "fsw3 " & integer'image(fsw(v, w, 3)) severity failure;
    assert fsw(v, w, 2) = -110 report "fsw2 " & integer'image(fsw(v, w, 2)) severity failure;
    assert fsn(5, 7, 3) = -8 and fsn(5, 7, 2) = -16 report "fsn" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
