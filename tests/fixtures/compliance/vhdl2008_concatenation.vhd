-- fsim: top=component_selected_default_batch56_cfg top=component_selected_default_binding_batch56(sim) top=component_unconstrained_array_ports_batch57(sim) top=bf_vhdl_composite_by_reference(sim) top=bf_vhdl_composite_parameter_copies(sim) top=composite_constants(sim) top=bf_concat_actual_runtime_length_call(a) top=bf_vhdl_concatenation_chain_bounds top=bf_vhdl_concatenation_constant_range(sim) top=bf_vhdl_concatenation_index_subtype_bounds(sim) top=bf_vhdl_concatenation_standard_rows top=bf_vhdl_concurrent_call_sensitivity top=q09_config_spec(t) top=v11_configuration_extended top=be_r5_vhdl_configuration_alternative_labels_cfg top=vhdl_configuration_generate_index_visibility_cfg top=vhdl_configuration_generate_null_range_low_20261126_cfg top=k5_conforming_expanded_name(a) top=bf_vhdl_constant_bound_std_ulogic_default(sim) top=bf_vhdl_constant_call_sensitivity std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_component_selected_default_batch56 ====
-- IEEE 1076-2008 7.3.2.1 and 7.3.3: package-selected component names are
-- retained, and an omitted binding with no same-name entity defaults OPEN.
package component_selected_default_pkg is
  component selected_leaf is
    port (result_out : out bit);
  end component;
end package;

entity component_selected_default_leaf is
  port (result_out : out bit);
end entity;

architecture implementation of component_selected_default_leaf is
begin
  result_out <= '1';
end architecture;

entity component_selected_default_batch56 is
end entity;

use work.component_selected_default_pkg;
architecture sim of component_selected_default_batch56 is
  component absent_component
  end component;
  signal observed : bit := '0';
begin
  selected : component component_selected_default_pkg.selected_leaf
    port map (observed);
  missing : component absent_component;

  check : process
  begin
    wait for 1 ns;
    assert observed = '1'
      report "FAIL: selected package component was not bound"
      severity error;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;

configuration component_selected_default_batch56_cfg
  of component_selected_default_batch56 is
  for sim
    for selected : component_selected_default_pkg.selected_leaf
      use entity work.component_selected_default_leaf(implementation);
    end for;
    for missing : absent_component
    end for;
  end for;
end configuration;


-- ==== vhdl_component_selected_default_binding_batch56 ====
-- IEEE 1076-2008 7.3.2.1 and 7.3.3: a package-selected component with no
-- explicit binding defaults to an entity named after the component itself.
package component_selected_default_binding_pkg is
  component component_selected_default_binding_leaf is
    port (result_out : out bit);
  end component;
end package;

entity component_selected_default_binding_leaf is
  port (result_out : out bit);
end entity;

architecture implementation of component_selected_default_binding_leaf is
begin
  result_out <= '1';
end architecture;

entity component_selected_default_binding_batch56 is
end entity;

use work.component_selected_default_binding_pkg;
architecture sim of component_selected_default_binding_batch56 is
  signal observed : bit := '0';
begin
  selected : component component_selected_default_binding_pkg.component_selected_default_binding_leaf
    port map (observed);

  check : process
  begin
    wait for 1 ns;
    assert observed = '1'
      report "FAIL: default-bound package component did not drive output"
      severity error;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_component_unconstrained_array_ports_batch57 ====
-- IEEE 1076-2019 5.3.2.2 and 14.3.5: undefined array index ranges on
-- component ports are obtained from their whole-object actual associations.
entity component_bits_echo_batch57 is
  port (
    data_in : in bit_vector;
    data_out : out bit_vector);
end entity;

architecture rtl of component_bits_echo_batch57 is
begin
  data_out <= data_in;

  check_bounds : process
  begin
    assert data_in'left = 4 and data_in'right = 7
      report "FAIL input bounds were not taken from the component actual"
      severity failure;
    assert data_out'left = 4 and data_out'right = 7
      report "FAIL output bounds were not taken from the component actual"
      severity failure;
    wait;
  end process;
end architecture;

entity component_string_echo_batch57 is
  port (
    text_in : in string;
    text_out : out string);
end entity;

architecture rtl of component_string_echo_batch57 is
begin
  text_out <= text_in;

  check_bounds : process
  begin
    assert text_in'left = 9 and text_in'right = 5
      report "FAIL STRING input bounds were not taken from the actual"
      severity failure;
    assert text_out'left = 9 and text_out'right = 5
      report "FAIL STRING output bounds were not taken from the actual"
      severity failure;
    wait;
  end process;
end architecture;

entity component_unconstrained_array_ports_batch57 is
end entity;

architecture sim of component_unconstrained_array_ports_batch57 is
  signal bits_in : bit_vector(4 to 7) := "1010";
  signal bits_out : bit_vector(4 to 7);
  signal text_in : string(9 downto 5) := "hello";
  signal text_out : string(9 downto 5);

  component component_bits_echo_batch57 is
    port (
      data_in : in bit_vector;
      data_out : out bit_vector);
  end component;

  component component_string_echo_batch57 is
    port (
      text_in : in string;
      text_out : out string);
  end component;

  for bits_child : component_bits_echo_batch57
    use entity work.component_bits_echo_batch57(rtl);
  for string_child : component_string_echo_batch57
    use entity work.component_string_echo_batch57(rtl);
begin
  bits_child : component_bits_echo_batch57
    port map (data_in => bits_in, data_out => bits_out);
  string_child : component_string_echo_batch57
    port map (text_in => text_in, text_out => text_out);

  check_values : process
  begin
    wait for 1 ns;
    assert bits_out = "1010"
      report "FAIL unconstrained component BIT_VECTOR port value"
      severity failure;
    assert text_out = "hello"
      report "FAIL unconstrained component STRING port value"
      severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_composite_by_reference ====
-- Also run alone (top bf_vhdl_composite_by_reference) by a kernel fast-path test in tests/fixtures/vhdl/; its counters
-- are this design's: keep it a top of its own here.
-- IEEE 1076-2008 4.2.2.1: array and record parameters of mode in and inout
-- may be passed by copy or by reference; fsim's native code passes a wide
-- in or inout formal by reference to the caller's variable (closure audit
-- item 1(a)). Every call's update must land in the actual: an array of
-- records with std_logic fields updated element by element over many calls
-- (a build that read the formal from a stale copy while writing the
-- caller's words lost all but the first calls' updates), an in formal read
-- many times, and a formal passed on to a nested call. (No design here
-- observes copy or reference: that would be erroneous.)
library ieee;
use ieee.std_logic_1164.all;

package bf_vhdl_composite_by_reference_pkg is
  type rec is record
    cnt  : integer;
    data : std_logic_vector(31 downto 0);
    ok   : boolean;
    name : string(1 to 20);
  end record;
  type arr_t is array (0 to 15) of rec;
  procedure touch(variable a : inout arr_t; i : in natural);
  procedure touch_twice(variable a : inout arr_t; i : in natural);
  function peek(a : arr_t; i : natural) return integer;
  function total(a : arr_t) return integer;
end package;

package body bf_vhdl_composite_by_reference_pkg is
  procedure touch(variable a : inout arr_t; i : in natural) is
  begin
    a(i).cnt := a(i).cnt + 1;
    a(i).data(i) := 'H';
  end procedure;
  -- The formal passed on by reference to another call, then updated here.
  procedure touch_twice(variable a : inout arr_t; i : in natural) is
  begin
    touch(a, i);
    a((i + 1) mod 16).cnt := a((i + 1) mod 16).cnt + 1;
  end procedure;
  function peek(a : arr_t; i : natural) return integer is
  begin
    return a(i).cnt;
  end function;
  function total(a : arr_t) return integer is
    variable s : integer := 0;
  begin
    for i in a'range loop
      s := s + a(i).cnt;
    end loop;
    return s;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_vhdl_composite_by_reference_pkg.all;

entity bf_vhdl_composite_by_reference is
end entity;

architecture sim of bf_vhdl_composite_by_reference is
begin
  process
    variable v : arr_t;
    variable s : integer := 0;
  begin
    for i in v'range loop
      v(i).cnt := 0;
      v(i).data := (others => 'U');
      v(i).ok := false;
      v(i).name := (others => ' ');
    end loop;
    for k in 1 to 4000 loop
      touch(v, k mod 16);
      s := (s + peek(v, k mod 16)) mod 65521;
    end loop;
    assert total(v) = 4000 report "touch total " & integer'image(total(v)) severity failure;
    for i in v'range loop
      assert v(i).cnt = 250 report "element " & integer'image(i) & " " & integer'image(v(i).cnt)
        severity failure;
      assert v(i).data(i) = 'H' and v(i).data((i + 1) mod 32) = 'U'
        report "element " & integer'image(i) & " data" severity failure;
    end loop;
    -- sum over k of the element's count after its update: 16 * (1 + .. + 250)
    assert s = (16 * 250 * 251 / 2) mod 65521 report "peek sum " & integer'image(s) severity failure;
    for k in 1 to 1600 loop
      touch_twice(v, k mod 16);
    end loop;
    assert total(v) = 4000 + 3200 report "touch_twice total " & integer'image(total(v)) severity failure;
    assert v(3).cnt = 250 + 200 report "touch_twice element " & integer'image(v(3).cnt) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_composite_parameter_copies ====
-- IEEE 1076-2008 4.2.2.1: array and record parameters of mode in and inout
-- of a variable class, as fsim passes them without a copy into the caller's
-- frame (closure audit item 1): an inout result reaches the actual on return
-- and repeated calls over a large array give the values of the calls. (A
-- design whose result depends on copy or reference, such as one variable
-- passed as both an inout and an in actual, is erroneous: not tested.)
entity bf_vhdl_composite_parameter_copies is
end entity;

architecture sim of bf_vhdl_composite_parameter_copies is
  type rec_t is record
    cnt  : integer;
    data : bit_vector(31 downto 0);
    name : string(1 to 8);
  end record;
  type arr_t is array (0 to 99) of rec_t;

  function total(a : arr_t) return integer is
    variable t : integer := 0;
  begin
    for i in a'range loop
      t := t + a(i).cnt;
    end loop;
    return t;
  end function;

  procedure bump(variable a : inout arr_t; i : in natural) is
  begin
    a(i).cnt := a(i).cnt + 1;
    a(i).name := "bumped  ";
  end procedure;

  procedure set_record(variable r : inout rec_t) is
  begin
    r.cnt := r.cnt * 2;
    r.data := x"DEADBEEF";
  end procedure;
begin
  process
    variable v : arr_t;
    variable r : rec_t;
    variable sum : integer := 0;
  begin
    for i in v'range loop
      v(i).cnt := i;
      v(i).data := (others => '0');
      v(i).name := "initial ";
    end loop;
    for k in 1 to 500 loop
      bump(v, k mod 100);
      sum := sum + total(v) mod 997;
    end loop;
    assert v(7).cnt = 12 report "bump count " & integer'image(v(7).cnt) severity failure;
    assert v(7).name = "bumped  " report "bump name" severity failure;
    assert total(v) = 4950 + 500 report "total " & integer'image(total(v)) severity failure;
    bump(v, 0);
    assert v(0).cnt = 6 report "inout result " & integer'image(v(0).cnt) severity failure;
    r.cnt := 21;
    r.data := (others => '0');
    r.name := "record  ";
    set_record(r);
    assert r.cnt = 42 and r.data = x"DEADBEEF" and r.name = "record  " report "record inout" severity failure;
    assert sum = 141648 report "sum " & integer'image(sum) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_composite_constants ====
-- IEEE 1076-2008 6.4.2.2 and 9.3.3: composite constants and signals whose
-- elements are integers, enumerations, vectors or records, declared in
-- packages and architectures, read with static and dynamic indices.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package composite_constants_pkg is
  type opcode_t is (op_nop, op_add, op_sub, op_jump);
  type cost_table_t is array (opcode_t) of natural;
  type rom_t is array (0 to 7) of unsigned(7 downto 0);
  type entry_t is record
    code  : opcode_t;
    width : natural;
    mask  : std_ulogic_vector(3 downto 0);
  end record;
  type entry_table_t is array (natural range <>) of entry_t;

  constant cost_c : cost_table_t := (op_nop => 1, op_jump => 4, others => 2);
  constant rom_c : rom_t := (
    x"11", x"22", x"33", x"44", x"55", x"66", x"77", x"88");
  constant entries_c : entry_table_t(0 to 2) := (
    (op_add, 8, "0011"), (op_sub, 16, "1100"), (op_jump, 32, "1010"));
end package;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.composite_constants_pkg.all;

entity composite_constants is
end entity;

architecture sim of composite_constants is
  type grid_t is array (0 to 2, 0 to 3) of integer;
  constant grid_c : grid_t := (
    (0, 1, 2, 3), (10, 11, 12, 13), (20, 21, 22, 23));
  type squares_t is array (1 to 6) of integer;
  constant squares_c : squares_t := (1, 4, 9, 16, 25, 36);
  type state_t is (idle, fetch, decode, execute);
  type next_t is array (state_t) of state_t;
  constant next_c : next_t := (idle => fetch, fetch => decode,
                               decode => execute, execute => idle);

  signal addr  : unsigned(2 downto 0) := (others => '0');
  signal data  : unsigned(7 downto 0);
  signal state : state_t := idle;
  signal clk   : std_ulogic := '0';
  signal done  : boolean := false;
begin
  clk <= not clk after 5 ns when not done;
  data <= rom_c(to_integer(addr));

  fsm : process (clk)
  begin
    if rising_edge(clk) then
      state <= next_c(state);
      addr <= addr + 1;
    end if;
  end process;

  stim : process
    variable failures : natural := 0;
    variable total    : natural := 0;
    variable index    : natural;
    variable op       : opcode_t;

    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    check(cost_c(op_nop) = 1 and cost_c(op_add) = 2
          and cost_c(op_jump) = 4, "enum-indexed package constant");
    for o in opcode_t loop
      total := total + cost_c(o);
    end loop;
    check(total = 9, "loop over enum-indexed constant");
    op := op_sub;
    check(cost_c(op) = 2, "dynamic enum index");
    check(rom_c(3) = x"44", "static rom index");
    index := 6;
    check(rom_c(index) = x"77", "dynamic rom index");
    check(grid_c(2, 1) = 21 and grid_c(1, 3) = 13, "2-d constant");
    total := 0;
    for i in squares_c'range loop
      total := total + squares_c(i);
    end loop;
    check(total = 91, "integer constant sum");
    check(entries_c(1).width = 16, "record element");
    check(entries_c(2).mask = "1010", "record vector element");
    check(entries_c(0).code = op_add, "record enum element");
    index := 2;
    check(entries_c(index).width = 32, "dynamic record index");
    check(next_c(next_c(idle)) = decode, "enum-valued table");

    wait until rising_edge(clk);
    wait for 1 ns;
    check(state = fetch, "fsm through constant table");
    check(data = x"22", "rom read in concurrent assignment");
    for step in 1 to 6 loop
      wait until rising_edge(clk);
    end loop;
    wait for 1 ns;
    check(state = execute, "fsm wraps");
    check(data = x"88", "rom read after wrap");
    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    done <= true;
    wait;
  end process;
end architecture;


-- ==== bf_concat_actual_runtime_length_call ====
-- A concatenation one of whose operands is a function result of a length
-- known only at run time (IEEE 1076-2008 9.2.5, 4.2.1), as the actual of a
-- formal of an unconstrained array type (4.2.2.2, 6.5.7.1): the formal takes
-- the concatenation's index range, its left bound the index subtype's left
-- bound when the left operand is a value of the array type. Also a STRING
-- concatenation of a STRING function result, which keeps its text.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
package bf_concat_actual_runtime_length_call_pkg is
  function len(val : std_logic_vector) return natural;
  function img(val : std_logic_vector) return string;
  function ints(val : integer_vector) return natural;
  function txt(s : string) return string;
end package;
package body bf_concat_actual_runtime_length_call_pkg is
  function len(val : std_logic_vector) return natural is
  begin
    return val'length;
  end function;
  function img(val : std_logic_vector) return string is
  begin
    return to_string(val);
  end function;
  function ints(val : integer_vector) return natural is
    variable sum : natural := 0;
  begin
    for i in val'range loop
      sum := sum + val(i);
    end loop;
    return sum;
  end function;
  function txt(s : string) return string is
  begin
    return "<" & s & ">";
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.bf_concat_actual_runtime_length_call_pkg.all;
entity bf_concat_actual_runtime_length_call is
end entity;
architecture a of bf_concat_actual_runtime_length_call is
  signal vv : integer := 8;
  impure function mk(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '0');
  begin
    r(n - 1) := '1';
    r(0) := '1';
    return r;
  end function;
  impure function mi(n : natural) return integer_vector is
    variable r : integer_vector(1 to n);
  begin
    for i in r'range loop
      r(i) := i;
    end loop;
    return r;
  end function;
  impure function ms(n : natural) return string is
    variable r : string(1 to n) := (others => 'q');
  begin
    return r;
  end function;
begin
  process
  begin
    wait for 1 ns;
    assert len(x"A" & mk(vv)) = 12 report "FAIL len left literal" severity failure;
    assert len(mk(vv) & x"A") = 12 report "FAIL len right literal" severity failure;
    assert len(mk(vv) & mk(vv - 2)) = 14 report "FAIL len two calls" severity failure;
    assert len(mk(vv) & '1') = 9 report "FAIL len element" severity failure;
    assert img("01" & mk(vv - 4)) = "011001"
      report "FAIL img " & img("01" & mk(vv - 4)) severity failure;
    assert ints(mi(vv - 5) & 10) = 16
      report "FAIL ints " & integer'image(ints(mi(vv - 5) & 10)) severity failure;
    assert txt("a" & ms(vv - 6)) = "<aqq>"
      report "FAIL txt " & txt("a" & ms(vv - 6)) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_concatenation_chain_bounds ====
-- The index range of a chain of "&" (IEEE 1076-2008 9.2.5): with every
-- operand a null array the result is the last one, however the chain is
-- nested; otherwise it starts at the index subtype's leftmost value. Rows of
-- an array of arrays keep their own bounds.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_concatenation_chain_bounds is
end entity;

architecture test of bf_vhdl_concatenation_chain_bounds is
  type ints is array (natural range <>) of integer;
  type rows is array (natural range <>) of std_logic_vector;

  function bounds(v : ints) return string is
  begin
    return integer'image(v'left) & " " & integer'image(v'right) & " " & integer'image(v'length);
  end function;

  function text_bounds(s : string) return string is
  begin
    return integer'image(s'left) & " " & integer'image(s'right);
  end function;

  function row_bounds(r : rows) return string is
  begin
    return integer'image(r'length) & " " & integer'image(r(r'left)'left) & " "
      & integer'image(r(r'left)'right);
  end function;

  function name(constant n : natural) return string is
  begin
    return "n" & integer'image(n);
  end function;

  constant a : ints(5 to 4) := (others => 0);
  constant b : ints(9 downto 12) := (others => 0);
  constant c : ints(3 to 1) := (others => 0);
  constant d : ints(7 to 8) := (1, 2);
  constant r1 : rows(0 to 0)(5 downto 2) := (0 => "0101");
  constant r2 : rows(3 to 3)(5 downto 2) := (3 => "1100");
  constant chain : string := name(1) & ", " & name(2) & ", " & name(3) & ": "
    & name(4) & "/" & name(5) & "/" & name(6);
begin
  process
    variable failures : natural := 0;
    procedure check(constant got, want : in string; constant what : in string) is
    begin
      if got /= want then
        report what & ": " & got & ", expected " & want severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    check(bounds(a & b & c), "3 1 0", "left nested");
    check(bounds(a & (c & b)), "9 12 0", "right nested");
    check(bounds((a & b) & (c & a)), "5 4 0", "nested on both sides");
    check(bounds((a & b) & (c & d)), "0 1 2", "last not null");
    check(bounds(a & d & c), "0 1 2", "middle not null");
    check(row_bounds(r1 & r2), "2 5 2", "two rows");
    check(row_bounds(r1 & r2 & r1), "3 5 2", "three rows");
    check(row_bounds(r1 & (r2 & r1) & r2), "4 5 2", "nested rows");
    check(chain, "n1, n2, n3: n4/n5/n6", "chain");
    check(text_bounds(name(1) & ", " & name(23) & ", " & name(456)), "1 13", "text");
    check(text_bounds("" & name(1) & "" & ("" & name(2))), "1 4", "text with null parts");
    if failures = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_concatenation_constant_range ====
-- IEEE 1076-2008 9.2.5, 5.3.2.2: an unconstrained constant initialized by a
-- concatenation has the concatenation's index range, from the index subtype
-- of its type; objects declared with that range (elaborated before the
-- process runs) get it too. A predefined logical operation has its (left)
-- operand's index range (9.2.2), so `not (A & B)` has the concatenation's.
-- IEEE.NUMERIC_STD's "not" returns L'LENGTH - 1 downto 0. (A binary
-- operation with a literal left operand: KF-1216-26.)
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_concatenation_constant_range is
end entity;

architecture sim of bf_vhdl_concatenation_constant_range is
  constant A : bit_vector(7 downto 4) := "1010";
  constant N : bit_vector(3 to 2) := "";
  constant S : string(5 to 7) := "abc";
  constant BC : bit_vector := "10" & "01" & '1';
  constant C1 : bit_vector := A & "1";
  constant C2 : bit_vector := N & "01";
  constant C3 : string := S & "de";
  constant C4 : bit_vector := '1' & A;
  constant BC_L : integer := BC'left;
  constant C1_L : integer := C1'left;
  constant C1_R : integer := C1'right;
  constant C4_L : integer := C4'left;
  -- A constant initialized by another such constant has its bounds.
  constant C5 : bit_vector := BC;
  constant C5_L : integer := C5'left;
  signal s5 : bit_vector(C5'range);
  constant L1 : bit_vector := not (A & "01");
  constant L2 : bit_vector := ("10" & "01") xor A;
  constant L3 : bit_vector := A and ("00" & "11");
  constant L4 : bit_vector := not "0101";
  constant L5 : bit_vector := not BC;
  constant L6 : std_logic_vector := not ("10" & "01");
  constant L1_L : integer := L1'left;
  constant L1_A : boolean := L1'ascending;
  signal sl1 : bit_vector(L1'range);
  constant U1 : unsigned := not to_unsigned(1, 8);
  signal su1 : unsigned(U1'range);
  signal sbc : bit_vector(BC'range);
  signal s1 : bit_vector(C1'range);
  signal s3 : string(C3'range);
begin
  process
  begin
    assert BC'left = 0 and BC'right = 4 and BC_L = 0 report "BC" severity failure;
    assert sbc'left = 0 and sbc'right = 4 and sbc'length = 5 report "sbc" severity failure;
    assert C1'left = 0 and C1'right = 4 and C1_L = 0 and C1_R = 4 report "C1" severity failure;
    assert s1'left = 0 and s1'right = 4 report "s1" severity failure;
    assert C2'left = 0 and C2'right = 1 report "C2" severity failure;
    assert C3'left = 1 and C3'right = 5 and s3'left = 1 and s3'right = 5 report "C3" severity failure;
    assert C4'left = 0 and C4'right = 4 and C4_L = 0 report "C4" severity failure;
    assert C5'left = 0 and C5'right = 4 and C5_L = 0 and s5'left = 0 and s5'right = 4
      report "C5" severity failure;
    assert L1'left = 0 and L1'right = 5 and L1'ascending and L1_L = 0 and L1_A
      and sl1'left = 0 and sl1'right = 5 report "L1" severity failure;
    assert L2'left = 0 and L2'right = 3 and L2'ascending report "L2" severity failure;
    assert L3'left = 7 and L3'right = 4 and not L3'ascending report "L3" severity failure;
    assert L4'left = 0 and L4'right = 3 and L4'ascending report "L4" severity failure;
    assert L5'left = 0 and L5'right = 4 and L5'ascending report "L5" severity failure;
    -- (STD_LOGIC_1164's "not" is a function: its result is 1 to the length.)
    assert L6'left = 1 and L6'right = 4 and L6'ascending report "L6" severity failure;
    assert U1'left = 7 and U1'right = 0 and not U1'ascending and U1(U1'high) = '1'
      and U1(U1'low) = '0' and su1'length = 8 report "U1" severity failure;
    assert L1 = "010110" and L2 = "0011" and L3 = "0010" and L4 = "1010" and L5 = "01100"
      and L6 = "0110" report "logical values" severity failure;
    assert BC = "10011" and C1 = "10101" and C4 = "11010" and C5 = BC report "values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_concatenation_index_subtype_bounds ====
-- A concatenation's result has the direction of the index subtype S of its
-- base type and S'LEFT as its left bound, whatever its operands' bounds;
-- when both operands are null it is the right operand (IEEE 1076-2008
-- 9.2.5 a, b). With an operand whose bounds are known only at run time (a
-- slice of an unconstrained formal) the result kept the left operand's
-- bounds: 2 to 7 for `f(2 to 4) & f(2 to 4)`, not 0 to 5.
-- xsim agrees; nvc 1.x rejects the concatenation of two null slices
-- ("missing choice for element 0") where 9.2.5 gives the right operand.
-- The same rules for the values of constants, and 8.5: the discrete range of a
-- slice gives its bounds in the written direction, so a null range gives a
-- null slice.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_concatenation_index_subtype_bounds is
end entity;

architecture sim of bf_vhdl_concatenation_index_subtype_bounds is
  subtype down_index is integer range 10 downto 0;
  type down_bits is array (down_index range <>) of bit;

  function join(a, b : std_logic_vector) return std_logic_vector is
  begin
    return a & b;
  end function;
  function identity(x : bit_vector) return bit_vector is
  begin
    return x;
  end function;
  function length_of(x : bit_vector) return integer is
  begin
    return x'length;
  end function;
  function first(x : std_logic_vector) return std_ulogic is
  begin
    return x(0);
  end function;

  constant word : std_logic_vector(7 downto 0) := "10100100";
  constant ones : bit_vector(0 to 7) := "11111111";
  constant joined : std_logic_vector := join(word(7 downto 6), word(1 downto 0));
  constant empty : std_logic_vector := word(2 downto 5);
  constant empty_sized : std_logic_vector(2 downto 5) := word(2 downto 5);
  constant two_empty : std_logic_vector := word(2 downto 5) & word(2 downto 5);
  constant empty_length : integer := length_of(ones(5 to 2));
  constant up : std_logic_vector(0 to 7) := x"96";
  constant leftmost : std_ulogic := first(up(3 to 3) & up(0 to 1));
  constant empty_count : integer := empty'length;
  constant two_empty_count : integer := two_empty'length;
  constant empty_equal : boolean := word(2 downto 5) = word(1 downto 2);
  constant empty_less : boolean := word(2 downto 5) < word(1 downto 0);
  constant empty_returned : integer := length_of(identity(ones(5 to 2)));
begin
  process
    variable errors : natural := 0;
    variable v8 : bit_vector(1 to 8) := "10110100";
    variable s8 : string(1 to 8) := "abcdefgh";
    variable d6 : down_bits(5 downto 0) := "101101";

    procedure check(what : string; left_got, right_got, left_want, right_want : integer) is
    begin
      if left_got /= left_want or right_got /= right_want then
        report what & ": got " & integer'image(left_got) & ","
          & integer'image(right_got) & ", expected " & integer'image(left_want)
          & "," & integer'image(right_want) severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure bits(what : string; v : bit_vector; l, r : integer; want : bit_vector) is
    begin
      check(what, v'left, v'right, l, r);
      if v /= want then
        report what & ": got " & to_string(v) & ", expected " & to_string(want)
          severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure text(what : string; v : string; l, r : integer; want : string) is
    begin
      check(what, v'left, v'right, l, r);
      if v /= want then
        report what & ": got " & v & ", expected " & want severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure down(what : string; v : down_bits; l, r : integer) is
    begin
      check(what, v'left, v'right, l, r);
    end procedure;

    procedure of_formal(f : bit_vector; s : string; d : down_bits) is
    begin
      bits("slice & slice", f(2 to 4) & f(2 to 4), 0, 5, "011011");
      bits("slice & element", f(2 to 4) & '1', 0, 3, "0111");
      bits("element & slice", '1' & f(2 to 4), 0, 3, "1011");
      bits("null & slice", f(3 to 2) & f(2 to 4), 0, 2, "011");
      bits("slice & null", f(2 to 4) & f(3 to 2), 0, 2, "011");
      bits("three slices", f(2 to 3) & f(5 to 5) & f(7 to 8), 0, 4, "01000");
      bits("null & null", f(3 to 2) & f(5 to 4), 5, 4, "");
      text("string slices", s(2 to 4) & s(6 to 7), 1, 5, "bcdfg");
      down("descending index subtype", d(4 downto 2) & d(1 downto 0), 10, 6);
    end procedure;
  begin
    of_formal(v8, s8, d6);
    bits("static slices", v8(2 to 4) & v8(2 to 4), 0, 5, "011011");
    check("constant result", joined'left, joined'right, 0, 3);
    assert joined = "1000" and joined(0) = '1' and joined(3) = '0'
      report "constant result: got " & to_string(joined) severity failure;
    check("null slice constant", empty_count, empty_sized'length, 0, 0);
    check("null slice constant bounds", empty_sized'left, empty_sized'right, 2, 5);
    check("two null slices", two_empty_count, empty_length, 0, 0);
    assert empty_equal and empty_less report "relations of null slices" severity failure;
    check("null array returned by a function", empty_returned, 0, 0, 0);
    assert leftmost = '1'
      report "element 0 of a concatenation passed to a function: got " & std_ulogic'image(leftmost) severity failure;
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_concatenation_standard_rows ====
-- A concatenation of arrays whose rows are BIT_VECTOR or STRING values has one
-- index per row, whatever the length of a row (IEEE 1076-2008 9.2.5, 5.3.2.2).
entity bf_vhdl_concatenation_standard_rows is
end entity;

architecture test of bf_vhdl_concatenation_standard_rows is
  type bit_rows is array (natural range <>) of bit_vector;
  type text_rows is array (natural range <>) of string;
  constant one : bit_rows(1 to 1)(7 downto 6) := (1 => "10");
  constant two : bit_rows(4 to 5)(7 downto 6) := (others => "01");
  constant pair : bit_rows := one & two;
  constant chain : bit_rows := one & two & one;
  constant lines : text_rows(4 to 5)(5 downto 2) := (others => "1100");
  constant text : text_rows := lines & lines;

  function bounds(rows : text_rows) return string is
  begin
    return integer'image(rows'left) & ":" & integer'image(rows'right);
  end function;
  function bounds(rows : bit_rows) return string is
  begin
    return integer'image(rows'left) & ":" & integer'image(rows'right);
  end function;
begin
  process
  begin
    assert pair'left = 0 and pair'right = 2 and pair'length = 3
      report "two operands " & bounds(pair) severity failure;
    assert chain'left = 0 and chain'right = 3 and chain'length = 4
      report "three operands " & bounds(chain) severity failure;
    assert chain(0) = "10" and chain(2) = "01" and chain(3) = "10"
      report "elements" severity failure;
    assert bounds(one & two) = "0:2" report "actual " & bounds(one & two) severity failure;
    assert text'left = 0 and text'right = 3 and text(3) = "1100"
      report "string rows " & bounds(text) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_concurrent_call_sensitivity ====
-- What a concurrent statement waits on: the signals its own expressions name, and the actuals a call associates with
-- formals of mode in and inout (IEEE 1076-2008 10.2, 11.3, 11.4, 11.6), whether or not the body reads them. Signals
-- that only the bodies of called subprograms read count for a process (all) alone.
entity bf_vhdl_concurrent_call_sensitivity is end entity;
architecture sim of bf_vhdl_concurrent_call_sensitivity is
  type counts is protected
    impure function hit(i : integer; b : boolean) return bit;
    impure function runs(i : integer) return natural;
  end protected;
  type counts is protected body
    type list is array (0 to 15) of natural;
    variable n : list;
    impure function hit(i : integer; b : boolean) return bit is
    begin
      n(i) := n(i) + 1;
      if b then return '1'; end if;
      return '0';
    end function;
    impure function runs(i : integer) return natural is begin return n(i); end function;
  end protected body;
  shared variable c : counts;
  type pair is record a, b : bit; end record;
  signal clk, d : bit := '0';
  signal r : pair;
  signal v : bit_vector(3 downto 0);
  signal o : bit_vector(0 to 15);
  signal u0, u1 : bit;
  impure function body_value return boolean is begin return d = '1'; end function;
  impure function body_event return boolean is begin return d'event; end function;
  impure function nested return boolean is begin return body_value; end function;
  function formal_only(signal s : in bit) return boolean is begin return true; end function;
  procedure none(signal s : in bit; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, true); end procedure;
  procedure other(signal s : in bit; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, d = '1'); end procedure;
  procedure drives(signal s : out bit; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, true); s <= x; end procedure;
  procedure both(signal s : inout bit; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, true); s <= '1'; end procedure;
  procedure value(b : in bit; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, true); end procedure;
  procedure whole(signal s : in pair; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, true); end procedure;
begin
  clk <= '1' after 5 ns, '0' after 10 ns;
  d <= '1' after 2 ns, '0' after 7 ns, '1' after 12 ns;
  r.a <= '1' after 3 ns;
  r.b <= '1' after 4 ns, '0' after 6 ns;
  v <= "0001" after 3 ns, "0011" after 6 ns, "0111" after 9 ns;
  o(0) <= c.hit(0, body_value);
  o(1) <= c.hit(1, body_event);
  o(2) <= c.hit(2, nested);
  o(3) <= c.hit(3, formal_only(clk));
  o(4) <= c.hit(4, body_value and d = '1');
  none(clk, 5);
  other(clk, 6);
  drives(u0, 7);
  both(u1, 8);
  value(clk, 9);
  none(r.b, 10);
  one_bit : none(v(1), 11);
  whole(s.a => r.a, s.b => clk, i => 12);
  process (all) begin o(13) <= c.hit(13, nested); end process;
  process (clk) begin o(14) <= c.hit(14, nested); end process;
  process (all) begin none(clk, 15); end process;
  process
    type list is array (0 to 15) of natural;
    constant expected : list := (1, 1, 1, 3, 4, 3, 3, 1, 2, 3, 3, 2, 4, 4, 3, 3);
  begin
    wait for 14 ns;
    for i in expected'range loop
      assert c.runs(i) = expected(i)
        report "statement " & integer'image(i) & " ran " & integer'image(c.runs(i)) & " times, expected "
          & integer'image(expected(i)) severity error;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_h6_q09_config_spec ====
-- IEEE 1076-2008 15.4.3, 7.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a configuration specification for an extended component. Gate BE H6 LRM-risk probe q09_config_spec. Vivado xsim 2025.2.1 passes.
entity q09_leaf is port (o : out integer); end entity;
architecture a of q09_leaf is begin o <= 6; end architecture;
entity q09_config_spec is end entity;
architecture t of q09_config_spec is
  component \C.y\ is port (o : out integer); end component;
  for \U.1\ : \C.y\ use entity work.q09_leaf(a);
  signal s : integer := 0;
begin
  \U.1\ : \C.y\ port map (o => s);
  process begin wait for 1 ns; if s = 6 then report "PASS"; else report "FAIL s=" & integer'image(s); end if; wait; end process;
end architecture;


-- ==== be_h6_v11_configuration_extended ====
-- IEEE 1076-2008 15.4.3, 7.3: extended entity, component, generic and port
-- names through binding and configuration (gate BE H6 LRM-risk probe
-- v11_configuration_extended; found E1, the linker split extended names at '.'). Vivado xsim
-- 2025.2.1 passes.
-- configuration declaration with extended labels and entity names (3.4)
entity v11_e is port (o : out integer); end entity;
architecture one of v11_e is begin o <= 1; end architecture;
architecture \Two.x\ of v11_e is begin o <= 2; end architecture;
entity v11_top is end entity;
architecture t of v11_top is
  component v11_e is port (o : out integer); end component;
  signal s : integer;
begin
  \U.1\ : v11_e port map (o => s);
  process begin
    wait for 1 ns;
    if s = 2 then report "PASS"; else report "FAIL" severity error; end if;
    wait;
  end process;
end architecture;
configuration v11_configuration_extended of v11_top is
  for t
    for \U.1\ : v11_e use entity work.v11_e(\Two.x\); end for;
  end for;
end configuration;


-- ==== be_r5_vhdl_configuration_alternative_labels ====
-- IEEE 1076-2008 3.4.2, 11.8: the generate specification of a block
-- configuration of an if or case generate statement is an alternative
-- label; the block configuration applies only to the block of that
-- alternative, and only if the alternative is chosen (a configuration of an
-- alternative that is not chosen is no error). One statement may have a
-- block configuration for each of its alternatives. The alternative label
-- follows `when` in a case generate alternative. Neither checker follows
-- 3.4.2 here: Vivado xsim 2025.2.1 accepts `for g (label)` but applies none
-- of these block configurations (FAIL 1 4 5 8 9); nvc 1.23.1 rejects it, and
-- with its own form `for label` (no VHDL syntax for an alternative) prints
-- PASS once the configurations of alternatives not chosen are removed (it
-- reports those labels as not visible).
entity be_r5_cfgalt_leaf is
  generic (v : integer := 0);
  port (o : out integer);
end entity;

architecture fast of be_r5_cfgalt_leaf is
begin
  o <= v + 100;
end architecture;

architecture other of be_r5_cfgalt_leaf is
begin
  o <= v + 200;
end architecture;

-- Analyzed last: the default binding (7.3.3) is also SLOW.
architecture slow of be_r5_cfgalt_leaf is
begin
  o <= v;
end architecture;

entity be_r5_vhdl_configuration_alternative_labels is
end entity;

architecture rtl of be_r5_vhdl_configuration_alternative_labels is
  component be_r5_cfgalt_leaf is
    generic (v : integer := 0);
    port (o : out integer);
  end component;
  signal case_o, if_o, else_o, nested_o, plain_o : integer;
begin
  case_gen : case 1 generate
    when selected_case : 1 =>
      c : be_r5_cfgalt_leaf generic map (v => 1) port map (o => case_o);
    when unused_case : others =>
      c : be_r5_cfgalt_leaf generic map (v => 2) port map (o => case_o);
  end generate;

  if_gen : if a1 : false generate
    c : be_r5_cfgalt_leaf generic map (v => 3) port map (o => if_o);
  elsif a2 : true generate
    c : be_r5_cfgalt_leaf generic map (v => 4) port map (o => if_o);
    inner : if true generate
      c : be_r5_cfgalt_leaf generic map (v => 5) port map (o => nested_o);
    end generate;
  else a3 : generate
    c : be_r5_cfgalt_leaf generic map (v => 6) port map (o => if_o);
  end generate;

  else_gen : if e1 : false generate
    c : be_r5_cfgalt_leaf generic map (v => 7) port map (o => else_o);
  else e2 : generate
    c : be_r5_cfgalt_leaf generic map (v => 8) port map (o => else_o);
  end generate;

  plain : be_r5_cfgalt_leaf generic map (v => 9) port map (o => plain_o);

  process
  begin
    wait for 1 ns;
    if case_o = 101 and if_o = 104 and nested_o = 205 and else_o = 208
        and plain_o = 9 then
      report "PASS";
    else
      report "FAIL " & integer'image(case_o) & " " & integer'image(if_o)
        & " " & integer'image(nested_o) & " " & integer'image(else_o)
        & " " & integer'image(plain_o) severity failure;
    end if;
    wait;
  end process;
end architecture;

configuration be_r5_vhdl_configuration_alternative_labels_cfg
    of be_r5_vhdl_configuration_alternative_labels is
  for rtl
    for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(slow); end for;
    for case_gen (selected_case)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(fast); end for;
    end for;
    for case_gen (unused_case)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(other); end for;
    end for;
    for if_gen (a1)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(other); end for;
    end for;
    for if_gen (a2)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(fast); end for;
      for inner
        for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(other); end for;
      end for;
    end for;
    for if_gen (a3)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(other); end for;
    end for;
    for else_gen (e2)
      for all : be_r5_cfgalt_leaf use entity work.be_r5_cfgalt_leaf(other); end for;
    end for;
  end for;
end configuration;


-- ==== vhdl_configuration_generate_index_visibility ====
-- IEEE 1076-2008 3.4.2, 12.3, 12.4: the generate specification of a block
-- configuration (`for g(k - offset)`) is a static expression of the type of
-- the generate parameter. Its names are resolved by visibility: K is made
-- visible by the configuration's use clause (another package declares a
-- homograph K, used by the architecture by selection but not visible
-- there), and OFFSET is declared in the configured architecture, visible at
-- the end of its declarative part.
-- K - OFFSET = 2 - 1 selects the occurrence g(1) only; g(0) and g(K) are
-- configured with the plain cell.
package vcgiv_pk is
  constant k : integer := 2;
end package;

package vcgiv_other is
  constant k : integer := 0;
end package;

entity vcgiv_cell is
  port (i : in bit; o : out bit);
end entity;

architecture inverted of vcgiv_cell is
begin
  o <= not i;
end architecture;

architecture plain of vcgiv_cell is
begin
  o <= i;
end architecture;

entity vhdl_configuration_generate_index_visibility is
end entity;

architecture sim of vhdl_configuration_generate_index_visibility is
  constant offset : integer := 1;
  -- The homograph K of the other package, named by selection (8.3).
  constant zero : integer := work.vcgiv_other.k;
  component vcgiv_cell is
    port (i : in bit; o : out bit);
  end component;
  signal x : bit_vector(0 to 2) := (others => bit'val(zero));
  signal y : bit_vector(0 to 2);
begin
  g : for n in 0 to 2 generate
    u : vcgiv_cell port map (i => x(n), o => y(n));
  end generate;

  process
  begin
    wait for 1 ns;
    if y = "010" then
      report "PASS";
    else
      report "FAIL: only g(1) is configured with the inverted cell" severity error;
    end if;
    wait;
  end process;
end architecture;

use work.vcgiv_pk.all;
configuration vhdl_configuration_generate_index_visibility_cfg of vhdl_configuration_generate_index_visibility is
  for sim
    for g(0)
      for u : vcgiv_cell
        use entity work.vcgiv_cell(plain);
      end for;
    end for;
    for g(k - offset)
      for u : vcgiv_cell
        use entity work.vcgiv_cell(inverted);
      end for;
    end for;
    for g(k)
      for u : vcgiv_cell
        use entity work.vcgiv_cell(plain);
      end for;
    end for;
  end for;
end configuration;


-- ==== vhdl_configuration_generate_null_range_low_20261126 ====
-- IEEE 1076-2008 3.4.2, 16.2.2: the generate specification of a block
-- configuration is a static expression. T'LOW and T'HIGH follow the
-- direction of T's range, not the order of its bounds: for the null range
-- NR = 2 to 1, NR'LOW is 2 (T'LEFT of an ascending range), so `for g(nr'low)`
-- selects g(2); `for g(dn'high - base - base)` selects g(1). g(0) and g(3)
-- keep the default binding (the most recently analyzed architecture, a1).
-- Verified on Vivado xsim 2025.2.1 (g(1) and g(2) bound to a2).
package vcgnrl_pkg is
  subtype nr is integer range 2 to 1;
  subtype dn is integer range 3 downto 0;
  constant base : integer := 1;
end package;

entity vcgnrl_leaf is
  generic (v : integer := 0);
  port (o : out integer);
end entity;

architecture a2 of vcgnrl_leaf is
begin
  o <= 200 + v;
end architecture;

architecture a1 of vcgnrl_leaf is
begin
  o <= 100 + v;
end architecture;

entity vhdl_configuration_generate_null_range_low_20261126 is
end entity;

architecture rtl of vhdl_configuration_generate_null_range_low_20261126 is
  component vcgnrl_leaf is
    generic (v : integer := 0);
    port (o : out integer);
  end component;
  type results is array (0 to 3) of integer;
  signal r : results;
begin
  g : for i in 0 to 3 generate
    u : vcgnrl_leaf generic map (v => i) port map (o => r(i));
  end generate;

  check : process
  begin
    wait for 1 ns;
    assert r = (100, 201, 202, 103)
      report "FAIL: r = " & integer'image(r(0)) & " " & integer'image(r(1))
        & " " & integer'image(r(2)) & " " & integer'image(r(3))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

use work.vcgnrl_pkg.all;
configuration vhdl_configuration_generate_null_range_low_20261126_cfg of vhdl_configuration_generate_null_range_low_20261126 is
  for rtl
    for g(nr'low)
      for u : vcgnrl_leaf
        use entity work.vcgnrl_leaf(a2);
      end for;
    end for;
    for g(dn'high - base - base)
      for u : vcgnrl_leaf
        use entity work.vcgnrl_leaf(a2);
      end for;
    end for;
  end for;
end configuration;


-- ==== k5_conforming_expanded_name ====
-- IEEE 1076-2019 4.10, its two allowed variations of lexical conformance:
-- a simple name replaced by an expanded name whose suffix it is, when both
-- denote the same declaration (also within the prefix of a selected name,
-- Note 1), and a numeric literal replaced by one of the same value. Each
-- body (and the full declaration of the deferred constant, 4.8) writes the
-- declaration's subtype through an expanded name or a default expression
-- through another literal of the same value, so it conforms and completes
-- the declaration.
-- Expected values predicted from the LRM; not run on xsim (unverified).
package k5_ce_pkg is
  subtype word is integer range 0 to 1000;
  constant base : word;
  function bump (n : word := 16) return word;
  procedure scale (n : in word; factor : in real := 1.0E1;
                   variable r : out real);
  function pick generic (type T) parameter (x : T; n : word := 2#1010#)
    return word;
end package;
package body k5_ce_pkg is
  constant base : work.k5_ce_pkg.word := 7;
  function bump (n : work.k5_ce_pkg.word := 16#10#)
    return work.k5_ce_pkg.word is
  begin
    return n + base;
  end function;
  procedure scale (n : in work.k5_ce_pkg.word; factor : in real := 10.0;
                   variable r : out real) is
  begin
    r := real(n) * factor;
  end procedure;
  function pick generic (type T) parameter (x : T; n : work.k5_ce_pkg.word := 10)
    return word is
  begin
    return n;
  end function;
end package body;
use work.k5_ce_pkg.all;
entity k5_conforming_expanded_name is end entity;
architecture a of k5_conforming_expanded_name is
  function pick_b is new pick generic map (T => boolean);
begin
  process
    variable r : real;
  begin
    assert base = 7 severity failure;
    assert bump = 23 severity failure;
    assert bump(1) = 8 severity failure;
    scale(3, r => r);
    assert r = 30.0 severity failure;
    assert pick_b(true) = 10 severity failure;
    assert pick_b(false, 4) = 4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_constant_bound_std_ulogic_default ====
-- IEEE 1076-2008 6.4.2.3, 5.2.1: the default of a scalar subtype is its
-- left bound, here a constant (`range lo to '1'`, lo = 'X'), in a variable
-- of the subtype, an array of it, a record field and an array element; the record's
-- other fields keep their own defaults (audit r24 F1: the whole record went
-- without defaults; before, the field read 'U').
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_constant_bound_std_ulogic_default is
end entity;

architecture sim of bf_vhdl_constant_bound_std_ulogic_default is
  constant lo : std_ulogic := 'X';
  subtype x01c is std_ulogic range lo to '1';
  type r1 is record
    k  : integer;
    x  : x01;
    b  : boolean;
    v  : std_logic_vector(3 downto 0);
    xc : x01c;
  end record;
  type a1 is array (0 to 1) of r1;
  type xa is array (0 to 3) of x01c;
begin
  process
    variable v1 : r1;
    variable va : a1;
    variable sx : x01c;
    variable xv : xa;
  begin
    assert sx = 'X' report "scalar " & std_logic'image(sx) severity failure;
    assert v1.xc = 'X' report "field " & std_logic'image(v1.xc) severity failure;
    assert v1.k = integer'left and v1.x = 'X' and not v1.b and v1.v = "UUUU"
      report "siblings " & integer'image(v1.k) & std_logic'image(v1.x) & boolean'image(v1.b)
      severity failure;
    assert va(1).xc = 'X' and va(1).k = integer'left and va(0).x = 'X'
      report "array element" severity failure;
    assert xv = xa'(others => 'X') report "array of the subtype " & std_logic'image(xv(1))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_constant_call_sensitivity ====
-- The sensitivity set follows the names in an expression, not its value (IEEE 1076-2008 10.2): the actual of a call
-- whose result is a constant counts, and a static slice counts for its own elements only (its longest static prefix).
entity bf_vhdl_constant_call_sensitivity is end entity;
architecture sim of bf_vhdl_constant_call_sensitivity is
  type counts is protected
    impure function hit(i : integer; b : boolean) return bit;
    impure function runs(i : integer) return natural;
  end protected;
  type counts is protected body
    type list is array (0 to 15) of natural;
    variable n : list;
    impure function hit(i : integer; b : boolean) return bit is
    begin
      n(i) := n(i) + 1;
      return '1';
    end function;
    impure function runs(i : integer) return natural is begin return n(i); end function;
  end protected body;
  shared variable c : counts;
  signal clk : bit;
  signal v : bit_vector(3 downto 0);
  signal o : bit_vector(0 to 15);
  function yes(s : bit) return boolean is begin return true; end function;
  function yes(n : integer) return boolean is begin return true; end function;
  function bits(s : bit) return bit_vector is begin return "01"; end function;
  function three(s : bit) return integer is begin return 3; end function;
  function through(s : bit) return integer is begin return three(s); end function;
  function positive_size(n : integer) return boolean is begin return true; end function;
  function ones(s : bit_vector) return boolean is begin return s = "11"; end function;
  function ones_of(signal s : bit_vector) return boolean is begin return s = "11"; end function;
begin
  clk <= '1' after 5 ns, '0' after 10 ns;
  v <= "0010" after 2 ns, "0011" after 4 ns, "0111" after 6 ns, "1111" after 8 ns;
  o(0) <= c.hit(0, yes(clk));
  o(1) <= c.hit(1, yes(v(1)));
  o(2) <= c.hit(2, yes(v'length));
  process (all) begin o(3) <= c.hit(3, yes(clk) and true); end process;
  o(4) <= c.hit(4, bits(clk) = "01");
  process (all) begin o(5) <= c.hit(5, through(clk) = 3); end process;
  o(6) <= c.hit(6, v(1 downto 0) = "11");
  o(7) <= c.hit(7, ones(v(1 downto 0)));
  o(8) <= c.hit(8, ones_of(v(1 downto 0)));
  process (all) begin o(9) <= c.hit(9, ones(v(1 downto 0))); end process;
  with v(3 downto 2) select o(10) <= c.hit(10, true) when "11", c.hit(10, false) when others;
  o(11) <= c.hit(11, v = "1111");
  o(12) <= c.hit(12, yes(clk) and ones(v(3 downto 2)));
  o(13) <= c.hit(13, positive_size(v'length));
  o(14) <= c.hit(14, positive_size(v'length) and yes(v(0)));
  process
    type list is array (0 to 14) of natural;
    constant expected : list := (3, 2, 1, 3, 3, 3, 3, 3, 3, 3, 3, 5, 5, 1, 2);
  begin
    wait for 14 ns;
    for i in expected'range loop
      assert c.runs(i) = expected(i)
        report "statement " & integer'image(i) & " ran " & integer'image(c.runs(i)) & " times, expected "
          & integer'image(expected(i)) severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
