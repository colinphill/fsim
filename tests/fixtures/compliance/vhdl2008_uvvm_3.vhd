-- fsim: top=bf_uvvm_range_choice_aggregate_runtime_bounds(t) top=bf_uvvm_real_times_physical(test) top=bf_uvvm_record_element_member_slice(t) top=bf_uvvm_record_element_slice_actual_copy_back(t) top=bf_uvvm_record_member_slice_copy(t) top=bf_uvvm_record_numeric_std_resolved(test) top=bf_uvvm_record_resolved_homograph(test) top=bf_uvvm_record_signal_formal_elements(t) top=bf_uvvm_reduction_of_runtime_length_vector(t) top=bf_uvvm_runtime_bounds_variable_initializer(t) top=bf_uvvm_runtime_bounds_whole_actual_and_element_slice(t) top=bf_uvvm_runtime_slice_image(t) top=bf_uvvm_runtime_slice_of_static_value(t) top=bf_uvvm_runtime_slice_target_runtime_value(t) top=bf_uvvm_scalar_constant_from_signal_formal(t) top=bf_uvvm_sibling_method_from_nested_subprogram(t) top=bf_uvvm_signal_actual_multidimensional_element(t) top=bf_uvvm_signal_formal_actual_range(test) top=bf_uvvm_signal_init_string_function(t) top=bf_uvvm_static_index_outside_range_unevaluated(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_uvvm_range_choice_aggregate_runtime_bounds ====
-- IEEE 1076-2008 9.3.3.3, 10.6.2.1: an array aggregate with one named
-- association whose choice is X'RANGE or X'REVERSE_RANGE has X's index
-- range; assigned to a variable whose bounds are known only when the
-- subprogram runs, its length must equal the target's and its elements are
-- assigned by position. X is the target itself (the UVVM uart_bfm_pkg
-- `data_value := (data_value'range => 'X')`), another such variable, or a
-- formal whose actual has static bounds.
-- nvc 1.23.1 PASS. Vivado xsim 2025.2.1 leaves W unchanged for the
-- 'REVERSE_RANGE choice (9.3.3.3 gives the aggregate V's reversed range, of
-- W's length), otherwise PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_range_choice_aggregate_runtime_bounds is
end entity;

architecture t of bf_uvvm_range_choice_aggregate_runtime_bounds is
  procedure fill(constant d : in std_logic_vector; constant n : in natural;
                 variable r1, r2, r3, r4 : out string) is
    variable v : std_logic_vector(n - 1 downto 0) := (others => '0');
    variable w : std_logic_vector(n + 2 downto 3);
  begin
    v := (v'range => 'X');
    r1 := to_string(v);
    v := (w'range => 'Z');
    r2 := to_string(v);
    v := (d'range => '1');
    r3 := to_string(v);
    w := (v'reverse_range => 'H');
    r4 := to_string(w);
  end procedure;
begin
  process
    variable n : natural := 3;
    variable r1, r2, r3, r4 : string(1 to 3);
    variable s1, s2, s3, s4 : string(1 to 5);
  begin
    fill("101", n, r1, r2, r3, r4);
    assert r1 = "XXX" and r2 = "ZZZ" and r3 = "111" and r4 = "HHH"
      report "FAIL three: " & r1 & r2 & r3 & r4 severity failure;
    n := 5;
    fill("01010", n, s1, s2, s3, s4);
    assert s1 = "XXXXX" and s2 = "ZZZZZ" and s3 = "11111" and s4 = "HHHHH"
      report "FAIL five: " & s1 & s2 & s3 & s4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_real_times_physical ====
-- IEEE 1076-2008 9.2.7: "*" of a physical value and a REAL, and "/" of a
-- physical value by a REAL, have the physical type. Here the REAL is known
-- only at run time and the result is negative, negative zero, or not a
-- whole number of primary units. UVVM's clock_generator_vvc waits for a sum
-- of such TIME products (its jitter).
-- The value is Tp'Val(INTEGER(REAL(Tp'Pos(P)) * F)) (9.2.7), and the
-- conversion rounds to the nearest integer (9.3.6). A value exactly half way
-- may round either way, so this fixture checks no such value.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: FAIL "rounding of
-- 1.8 um" (xsim truncates toward zero: 0.6 um gives 0 um).
entity bf_uvvm_real_times_physical is
end entity;

architecture test of bf_uvvm_real_times_physical is
  type distance is range -1000000 to 1000000
    units
      um;
      mm = 1000 um;
    end units;
begin
  process
    variable r : real := 0.25;
    variable h : real := 0.5;
    variable z : real := 0.0;
    variable two : time := 2 ns;
    variable d : distance := 3 um;
    variable t : time;
    variable x : distance;
  begin
    t := (r - 0.5) * two;
    assert t = -500 ps report "FAIL negative product" severity failure;
    t := two * (r - 0.75);
    assert t = -1 ns report "FAIL negative product, REAL on the right"
      severity failure;
    t := two / (r - 0.5);
    assert t = -8 ns report "FAIL negative quotient" severity failure;
    t := (z * (-1.0)) * two;
    assert t = 0 fs report "FAIL negative zero product" severity failure;
    t := r * two;
    assert t = 500 ps report "FAIL positive product" severity failure;
    t := two - (r - 0.5) * two + (h - 0.75) * two;
    assert t = 2 ns report "FAIL sum of products" severity failure;
    x := (h + 0.1) * d;
    assert x = 2 um report "FAIL rounding of 1.8 um" severity failure;
    x := d * (0.1 - h);
    assert x = -1 um report "FAIL rounding of -1.2 um" severity failure;
    x := d * (-h - 0.1);
    assert x = -2 um report "FAIL rounding of -1.8 um" severity failure;
    x := d / 4.0;
    assert x = 1 um report "FAIL rounding of 0.75 um" severity failure;
    x := (0.1 * h) * d;
    assert x = 0 um report "FAIL rounding of 0.15 um" severity failure;
    x := d * (r - 1.0) * 1000.0;
    -- The products associate left: -2.25 um rounds to -2 um first.
    assert x = -2000 um report "FAIL product of products" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_record_element_member_slice ====
-- A slice of an element of a record that is itself an element of an array
-- (`v(i).proc_call(1 to n)`, IEEE 1076-2008 8.3, 8.5) as an assignment
-- target: its index range is the record element's (5.3.2.2), with static or
-- run-time bounds and a static or run-time index. UVVM func_cov_pkg
-- create_bin_single: v_ret(0).proc_call(1 to C_PROC_CALL_NORMALISED'length)
-- := C_PROC_CALL_NORMALISED.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_record_element_member_slice_pkg is
  constant C_MAX : natural := 12;
  type t_bin is record
    num : natural;
    proc_call : string(1 to C_MAX);
  end record;
  type t_bin_array is array (natural range <>) of t_bin;
  function mk(s : string) return t_bin_array;
end package;
package body bf_uvvm_record_element_member_slice_pkg is
  function mk(s : string) return t_bin_array is
    constant C_N : string(1 to s'length) := s;
    variable v : t_bin_array(0 to 0);
  begin
    v(0).num := 1;
    v(0).proc_call := (others => '.');
    if C_N'length > C_MAX then
      v(0).proc_call := C_N(1 to C_MAX - 3) & "...";
    else
      v(0).proc_call(1 to C_N'length) := C_N;
    end if;
    return v;
  end function;
end package body;
use work.bf_uvvm_record_element_member_slice_pkg.all;
entity bf_uvvm_record_element_member_slice is
end entity;
architecture t of bf_uvvm_record_element_member_slice is
begin
  process
    variable r : t_bin_array(0 to 0);
    variable v : t_bin_array(0 to 2);
    variable n : natural := 3;
    variable i : natural := 1;
  begin
    r := mk("abc");
    assert r(0).proc_call = "abc........."
      report "FAIL short " & r(0).proc_call severity failure;
    r := mk("abcdefghijklmnop");
    assert r(0).proc_call = "abcdefghi..."
      report "FAIL long " & r(0).proc_call severity failure;
    for k in v'range loop
      v(k).proc_call := (others => '.');
    end loop;
    v(0).proc_call(1 to 3) := "abc";
    v(0).proc_call(5 to n + 4) := "xyz";
    v(i).proc_call(2 to 4) := "def";
    v(i + 1).proc_call(n to n + 2) := "ghi";
    assert v(0).proc_call = "abc.xyz....."
      report "FAIL v0 " & v(0).proc_call severity failure;
    assert v(1).proc_call = ".def........"
      report "FAIL v1 " & v(1).proc_call severity failure;
    assert v(2).proc_call = "..ghi......."
      report "FAIL v2 " & v(2).proc_call severity failure;
    assert v(1).proc_call(2 to 4) = "def" and v(i).proc_call(n - 1 to n + 1) = "def"
      report "FAIL read" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_record_element_slice_actual_copy_back ====
-- IEEE 1076-2008 4.2.2.2, 6.5.7.1, 8.3, 8.5: the actual of an inout or out
-- variable formal is a slice or an element of a record element of a
-- variable (the UVVM uart_tx_vvc shape `random(seed1, seed2,
-- v_cmd.data(v_num_data_bits - 1 downto 0))`). The slice has static bounds
-- or bounds known only when the call runs; on return the formal's value is
-- copied into those elements of the record element, and no other element
-- of the record changes.
-- nvc 1.23.1 PASS; Vivado xsim 2025.2.1 PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_record_element_slice_actual_copy_back is
end entity;

architecture t of bf_uvvm_record_element_slice_actual_copy_back is
  type t_inner is record
    bits : std_logic_vector(7 downto 0);
    tag : natural;
  end record;
  type t_cmd is record
    data : std_logic_vector(15 downto 0);
    num_words : natural;
    inner : t_inner;
  end record;
  type t_cmds is array (0 to 2) of t_cmd;

  procedure fill(variable v_target : inout std_logic_vector) is
    variable v_length : integer := v_target'length;
  begin
    for i in 0 to v_length - 1 loop
      v_target(v_target'right + i) := '1' when i mod 2 = 0 else '0';
    end loop;
  end procedure;

  procedure set_one(variable b : out std_logic) is
  begin
    b := '1';
  end procedure;
begin
  process
    variable v_cmd : t_cmd := ((others => 'Z'), 7, ((others => 'Z'), 9));
    variable v_cmds : t_cmds := (others => ((others => 'Z'), 3, ((others => 'Z'), 4)));
    variable n : natural := 5;
  begin
    fill(v_cmd.data(4 downto 0));
    assert v_cmd.data = "ZZZZZZZZZZZ10101" report "FAIL static slice: " & to_string(v_cmd.data) severity failure;
    for idx in 1 to 2 loop
      fill(v_cmd.data(n + 7 downto 8));
      n := n + 1;
    end loop;
    assert v_cmd.data = "ZZ010101ZZZ10101" report "FAIL run-time slice: " & to_string(v_cmd.data) severity failure;
    set_one(v_cmd.data(15));
    fill(v_cmd.inner.bits(n - 4 downto 1));
    assert v_cmd.data = "1Z010101ZZZ10101" and v_cmd.num_words = 7
      report "FAIL element: " & to_string(v_cmd.data) severity failure;
    assert v_cmd.inner.bits = "ZZZZ101Z" and v_cmd.inner.tag = 9
      report "FAIL nested: " & to_string(v_cmd.inner.bits) severity failure;
    fill(v_cmds(1).data(n - 1 downto 0));
    assert v_cmds(1).data = "ZZZZZZZZZ1010101" and v_cmds(1).num_words = 3
      and v_cmds(0).data = (15 downto 0 => 'Z') and v_cmds(2).data = (15 downto 0 => 'Z')
      report "FAIL array element: " & to_string(v_cmds(1).data) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_record_member_slice_copy ====
-- A slice of a record element with bounds known only at run time as an
-- assignment target, the target a record out formal (IEEE 1076-2008 8.3,
-- 8.5, 10.6.2.1; UVVM func_cov_pkg copy_bins_in_bin_array).
-- nvc 1.23.1 and xsim 2025.2.1: PASS.
package bf_uvvm_record_member_slice_copy_pkg is
  type t_cov_bin_type is (VAL, RAN, TRN);
  constant C_VALS : positive := 4;
  constant C_NEW : positive := 6;
  type t_new_bin is record
    contains : t_cov_bin_type;
    values : integer_vector(0 to C_VALS - 1);
    num_values : natural range 0 to C_VALS;
  end record;
  type t_new_bin_vector is array (natural range <>) of t_new_bin;
  type t_new_cov_bin is record
    bin_vector : t_new_bin_vector(0 to C_NEW - 1);
    num_bins : natural range 0 to C_NEW;
    proc_call : string(1 to 8);
  end record;
  type t_new_bin_array is array (natural range <>) of t_new_cov_bin;
  procedure copy_bins_in_bin_array(constant bin_array : in t_new_bin_array; variable cov_bin : out t_new_cov_bin);
end package;
package body bf_uvvm_record_member_slice_copy_pkg is
  procedure copy_bins_in_bin_array(constant bin_array : in t_new_bin_array; variable cov_bin : out t_new_cov_bin) is
    variable v_num_bins : natural := 0;
  begin
    for i in bin_array'range loop
      if v_num_bins + bin_array(i).num_bins > C_NEW then
        return;
      end if;
      cov_bin.bin_vector(v_num_bins to v_num_bins + bin_array(i).num_bins - 1) := bin_array(i).bin_vector(0 to bin_array(i).num_bins - 1);
      v_num_bins := v_num_bins + bin_array(i).num_bins;
    end loop;
    cov_bin.num_bins := v_num_bins;
  end procedure;
end package body;
use work.bf_uvvm_record_member_slice_copy_pkg.all;
entity bf_uvvm_record_member_slice_copy is end entity;
architecture t of bf_uvvm_record_member_slice_copy is
begin
  process
    variable a : t_new_bin_array(0 to 1);
    variable r : t_new_cov_bin;
  begin
    a(0).num_bins := 2;
    a(0).bin_vector(0) := (VAL, (1, 2, 3, 4), 4);
    a(0).bin_vector(1) := (RAN, (5, 6, 0, 0), 2);
    a(1).num_bins := 1;
    a(1).bin_vector(0) := (TRN, (7, 8, 9, 0), 3);
    copy_bins_in_bin_array(a, r);
    assert r.num_bins = 3 report "FAIL num" severity failure;
    assert r.bin_vector(0).values = (1, 2, 3, 4) and r.bin_vector(1).contains = RAN
      and r.bin_vector(2).contains = TRN and r.bin_vector(2).values(2) = 9 and r.bin_vector(2).num_values = 3
      report "FAIL bins" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_record_numeric_std_resolved ====
-- IEEE 1076-2019 6.4.2.3, 14.7.3.2, 16.8.5.2: a record signal whose elements
-- are all of resolved subtypes may have several sources; NUMERIC_STD's
-- UNSIGNED is `(resolved) UNRESOLVED_UNSIGNED`, resolved element by element
-- by STD_LOGIC_1164.RESOLVED. UVVM's t_sbi_if (cs : std_logic; addr :
-- unsigned; ...) is driven by a VVC and a DUT; fsim reported
-- FSIM-ELAB-DRV-001 (unresolved signal with multiple sources).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_uvvm_record_numeric_std_resolved_pkg is
  type t_if is record
    cs    : std_logic;
    addr  : unsigned;
    wdata : std_logic_vector;
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_record_numeric_std_resolved_pkg.all;

entity bf_uvvm_record_numeric_std_resolved_driver is
  port (bus_if : inout t_if);
end entity;

architecture rtl of bf_uvvm_record_numeric_std_resolved_driver is
begin
  process
  begin
    bus_if.cs    <= 'Z';
    bus_if.addr  <= "ZZ01";
    bus_if.wdata <= "ZZZZZZZZ";
    wait for 1 ns;
    bus_if.cs <= '1';
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_record_numeric_std_resolved_pkg.all;

entity bf_uvvm_record_numeric_std_resolved is
end entity;

architecture test of bf_uvvm_record_numeric_std_resolved is
  signal bus_if : t_if(addr(3 downto 0), wdata(7 downto 0));
begin
  i_driver : entity work.bf_uvvm_record_numeric_std_resolved_driver
    port map (bus_if => bus_if);

  process
  begin
    bus_if.cs    <= 'Z';
    bus_if.addr  <= "10ZZ";
    bus_if.wdata <= x"A5";
    wait for 2 ns;
    assert bus_if.cs = '1' report "FAIL cs" severity failure;
    assert std_logic_vector(bus_if.addr) = "1001"
      report "FAIL addr " & to_string(std_logic_vector(bus_if.addr))
      severity failure;
    assert bus_if.wdata = x"A5" report "FAIL wdata" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_record_resolved_homograph ====
-- IEEE 1076-2019 4.6, 16.7: a record subtype resolved by a user function
-- named `resolved` resolves with that function, although
-- IEEE.STD_LOGIC_1164.RESOLVED (STD_ULOGIC_VECTOR -> STD_ULOGIC) is visible
-- under the same designator: only a function of the record type can resolve
-- it. A driver that has not been assigned yet contributes the signal's
-- initial value (14.7.3.2). UVVM td_target_support_pkg: `subtype
-- t_vvc_target_record is resolved t_vvc_target_record_unresolved;` resolved
-- bit by bit by the STD_LOGIC table gave vvc_instance_idx X..X1
-- (F-BF-UVVM-DEMO-INTEGER-X).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1 does not run it (XSIM
-- 43-3239: no resolution function returning a composite).
library ieee;
use ieee.std_logic_1164.all;

package bf_uvvm_record_resolved_homograph_pkg is
  type t_channel is (NA, RX, TX);
  type t_target_unresolved is record
    trigger  : std_logic;
    name     : string(1 to 4);
    idx      : integer;
    channel  : t_channel;
  end record;
  constant C_DEFAULT : t_target_unresolved :=
    (trigger => 'L', name => "????", idx => -1, channel => NA);
  type t_target_drivers is array (natural range <>) of t_target_unresolved;
  function resolved(drivers : t_target_drivers) return t_target_unresolved;
  subtype t_target is resolved t_target_unresolved;
  procedure select_target(signal target : inout t_target; idx : integer);
end package;

package body bf_uvvm_record_resolved_homograph_pkg is
  -- The driver whose index is set wins; none: the first driver's value.
  function resolved(drivers : t_target_drivers) return t_target_unresolved is
    variable result : t_target_unresolved := drivers(drivers'low);
  begin
    for i in drivers'range loop
      if drivers(i).idx /= -1 then
        result := drivers(i);
      end if;
    end loop;
    return result;
  end function;

  procedure select_target(signal target : inout t_target; idx : integer) is
  begin
    target.idx <= idx;
    target.channel <= RX;
    wait for 0 ns;
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_record_resolved_homograph_pkg.all;

entity bf_uvvm_record_resolved_homograph is
end entity;

architecture test of bf_uvvm_record_resolved_homograph is
  signal target : t_target := C_DEFAULT;
  -- STD_LOGIC keeps the native RESOLVED table.
  signal wire : std_logic := 'Z';
begin
  -- A second driver that assigns only later: until then it contributes the
  -- initial value.
  later : process
  begin
    wait for 100 ns;
    select_target(target, 2);
    wait;
  end process;

  wire_low : process
  begin
    wire <= 'L';
    wait;
  end process;

  main : process
  begin
    wire <= '1';
    select_target(target, 1);
    assert target.idx = 1
      report "FAIL record resolution: idx " & integer'image(target.idx)
      severity failure;
    assert target.channel = RX report "FAIL record resolution: channel"
      severity failure;
    assert target.trigger = 'L' report "FAIL record resolution: trigger"
      severity failure;
    assert wire = '1' report "FAIL std_logic resolution" severity failure;
    wait for 200 ns;
    -- Both drivers set an index: the later one in driver order wins.
    assert target.idx = 1 or target.idx = 2
      report "FAIL record resolution after the second driver"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_record_signal_formal_elements ====
-- A signal formal of a record type with unconstrained elements takes the
-- element constraints of its actual (IEEE 1076-2008 4.2.2.3, 6.5.6.3,
-- 5.3.3): assignments to the formal's elements drive those elements of the
-- actual. UVVM sbi_bfm_pkg: signal sbi_if : inout t_sbi_if, with
-- t_sbi_if(addr(..), wdata(..), rdata(..)) in the test bench.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_uvvm_record_signal_formal_elements_pkg is
  type t_if is record
    cs    : std_logic;
    addr  : unsigned;
    wdata : std_logic_vector;
  end record;
  procedure wd(signal sif : inout t_if);
  procedure wd_via(signal wdata : inout std_logic_vector);
  procedure wv(signal sif : inout t_if);
end package;
package body bf_uvvm_record_signal_formal_elements_pkg is
  procedure wd(signal sif : inout t_if) is
  begin
    sif.wdata <= x"A5";
    sif.cs <= '1';
    sif.addr <= (sif.addr'range => '1');
    wait for 1 ns;
  end procedure;
  procedure wd_via(signal wdata : inout std_logic_vector) is
  begin
    wdata <= x"3C";
    wait for 1 ns;
  end procedure;
  procedure wv(signal sif : inout t_if) is
  begin
    wd_via(sif.wdata);
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_record_signal_formal_elements_pkg.all;
entity bf_uvvm_record_signal_formal_elements is
end entity;
architecture t of bf_uvvm_record_signal_formal_elements is
  signal sif : t_if(addr(3 downto 0), wdata(7 downto 0));
begin
  process
  begin
    wd(sif);
    assert sif.wdata = x"A5" report "FAIL wdata " & to_hstring(sif.wdata) severity failure;
    assert sif.cs = '1' report "FAIL cs" severity failure;
    assert sif.addr = "1111" report "FAIL addr " & to_hstring(sif.addr) severity failure;
    wv(sif);
    assert sif.wdata = x"3C" report "FAIL via " & to_hstring(sif.wdata) severity failure;
    assert sif.cs = '1' and sif.addr = "1111" report "FAIL kept" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_reduction_of_runtime_length_vector ====
-- IEEE 1076-2008 9.2.2, 16.7: the unary logical operators (reductions) of a
-- vector whose length is known only when the subprogram runs: a variable
-- sized by a record element of a constant formal whose actual is a variable
-- (the UVVM uart_bfm_pkg shape: `variable v : std_logic_vector(
-- config.num_data_bits - 1 downto 0)` and `odd_parity` returning
-- `xnor(data)`), in operator and function-call form, and of an
-- unconstrained formal with such an actual. Null vectors give the
-- operator's identity (a NUM_DATA_BITS of 0 makes V and B null); STD_ULOGIC
-- metavalues follow the 1164 tables.
-- nvc 1.23.1 PASS. Vivado xsim 2025.2.1 differs only on `and` of a null
-- BIT_VECTOR ('0'; 9.2.2 gives '1'), otherwise PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_reduction_of_runtime_length_vector is
end entity;

architecture t of bf_uvvm_reduction_of_runtime_length_vector is
  type t_cfg is record
    num_data_bits : natural range 0 to 8;
    parity_odd : boolean;
  end record;

  function odd_parity(constant data : std_logic_vector) return std_logic is
  begin
    return xnor(data);
  end function;

  function all_set(constant data : bit_vector) return bit is
  begin
    return and data;
  end function;

  procedure reduce(constant data : in std_logic_vector; constant config : in t_cfg;
                   variable r_and, r_or, r_xor, r_nand, r_nor, r_xnor, r_call, r_parity : out std_logic;
                   variable r_bit : out bit) is
    variable v : std_logic_vector(config.num_data_bits - 1 downto 0);
    variable b : bit_vector(0 to config.num_data_bits - 1);
  begin
    if data'length = config.num_data_bits then
      v := data;
      b := to_bitvector(data);
    end if;
    r_and := and v;
    r_or := or v;
    r_xor := xor v;
    r_nand := nand v;
    r_nor := nor v;
    r_xnor := xnor v;
    r_call := or(v);
    r_parity := odd_parity(v);
    r_bit := all_set(b);
  end procedure;
begin
  process
    variable cfg : t_cfg := (8, true);
    variable a, o, x, na, no, xn, c, p : std_logic;
    variable bt : bit;
  begin
    reduce(x"47", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = '0' and o = '1' and x = '0' report "FAIL x47 and/or/xor" severity failure;
    assert na = '1' and no = '0' and xn = '1' report "FAIL x47 nand/nor/xnor" severity failure;
    assert c = '1' and p = '1' and bt = '0' report "FAIL x47 call forms" severity failure;

    cfg := (5, true);
    reduce("11111", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = '1' and o = '1' and x = '1' report "FAIL ones and/or/xor" severity failure;
    assert na = '0' and no = '0' and xn = '0' and p = '0' and bt = '1' report "FAIL ones others" severity failure;

    reduce("1H1L1", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = '0' and o = '1' and x = '0' report "FAIL weak values" severity failure;

    reduce("1X111", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = 'X' and o = '1' and x = 'X' and xn = 'X' report "FAIL metavalue" severity failure;

    reduce("0U000", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = '0' and o = 'U' and x = 'U' report "FAIL uninitialized" severity failure;

    cfg := (0, true);
    reduce(x"47", cfg, a, o, x, na, no, xn, c, p, bt);
    assert a = '1' and o = '0' and x = '0' report "FAIL null and/or/xor" severity failure;
    assert na = '0' and no = '1' and xn = '1' and bt = '1' report "FAIL null others" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_runtime_bounds_variable_initializer ====
-- IEEE 1076-2008 5.3.2.2, 6.4.2.4, 14.4.2.5: a variable of a fully
-- constrained array subtype whose bounds are evaluated when its declaration
-- is elaborated (here from a record element of a constant formal whose
-- actual is a variable) has those bounds; its initial value is assigned to
-- it element by element (10.6.2.1), and its elements are indexed by its own
-- index range. The UVVM uart_bfm_pkg shape: `variable v_data_value :
-- std_logic_vector(config.num_data_bits - 1 downto 0) := ...` read as
-- `tx <= v_data_value(j)` in `for j in v'low to v'high`.
-- nvc 1.23.1 PASS. Vivado xsim 2025.2.1 rejects it at static elaboration
-- (VRFC 10-666: it sizes v from one call's actual although CONFIG's actual
-- is a variable).
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_runtime_bounds_variable_initializer is
end entity;

architecture t of bf_uvvm_runtime_bounds_variable_initializer is
  type t_cfg is record
    num_data_bits : natural range 1 to 8;
    first : natural;
  end record;
  signal tx : std_logic := '0';
  signal seen : std_logic_vector(0 to 7) := (others => '0');

  procedure transmit(constant data : in std_logic_vector; signal tx : inout std_logic;
                     signal seen : inout std_logic_vector; constant config : in t_cfg) is
    variable v : std_logic_vector(config.num_data_bits - 1 downto 0) := data;
    variable w : std_logic_vector(config.first to config.first + config.num_data_bits - 1) := data;
  begin
    assert v'left = config.num_data_bits - 1 and v'right = 0 report "FAIL v range" severity failure;
    assert w'left = config.first and w'length = config.num_data_bits report "FAIL w range" severity failure;
    for j in v'low to v'high loop
      tx <= v(j);
      wait for 1 ns;
      seen(j) <= tx;
    end loop;
    assert w(config.first) = data(data'left) report "FAIL w left element" severity failure;
    w(config.first + 1) := not w(config.first + 1);
    assert w(config.first + 1) /= data(data'left + 1) report "FAIL w write" severity failure;
  end procedure;
begin
  process
    variable cfg : t_cfg := (5, 3);
  begin
    transmit("10110", tx, seen, cfg);
    wait for 1 ns;
    assert seen(0 to 4) = "01101" report "FAIL bits 5" severity failure;
    cfg := (8, 0);
    transmit(x"c5", tx, seen, cfg);
    wait for 1 ns;
    assert seen = "10100011" report "FAIL bits 8" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_runtime_bounds_whole_actual_and_element_slice ====
-- IEEE 1076-2008 4.2.2.2, 8.5, 10.6.2.1: variables whose index ranges are
-- known only when the subprogram runs (bounds from a variable), the UVVM
-- uart_bfm_pkg uart_expect shape. A whole such variable is the actual of an
-- unconstrained out or inout formal, which takes its bounds and gives the
-- value back. A slice, of static or run-time bounds, of an element of an
-- array of such bounds is assigned a value of static length or one of
-- run-time length; so is a slice of an element of an array an access value
-- designates. Elements are matched by position; the rest of each element
-- keeps its value.
-- nvc 1.23.1 PASS. Vivado xsim 2025.2.1 stops at the slice of the
-- designated array's element ("Slice range direction downto does not match
-- prefix slice direction to": it takes the array's direction, not the
-- element's, 8.5); without that line its results match.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_runtime_bounds_whole_actual_and_element_slice is
end entity;

architecture t of bf_uvvm_runtime_bounds_whole_actual_and_element_slice is
  type t_fifo is array (natural range <>) of std_logic_vector(7 downto 0);
  type t_fifo_ptr is access t_fifo;

  procedure receive(variable data_value : out std_logic_vector) is
  begin
    data_value := (data_value'range => 'X');
    for i in data_value'range loop
      data_value(i) := '1' when i mod 2 = 0 else '0';
    end loop;
  end procedure;

  procedure flip(variable data_value : inout std_logic_vector) is
  begin
    for i in data_value'range loop
      data_value(i) := not data_value(i);
    end loop;
  end procedure;

  procedure expect(constant entries, bits : in natural; variable r : out string) is
    variable v_entries : natural := entries;
    variable v_bits : natural := bits;
    variable v_data : std_logic_vector(v_bits - 1 downto 0);
    variable v_fifo : t_fifo(0 to v_entries - 1) := (others => (others => '0'));
    variable v_heap : t_fifo_ptr := new t_fifo'(0 to 2 => x"00");
    variable idx : natural := 1;
    variable two : natural := 2;
  begin
    receive(v_data);
    v_fifo(idx)(v_data'length - 1 downto 0) := v_data;
    flip(v_data);
    v_fifo(idx + 1)(v_bits + 1 downto 2) := v_data;
    v_fifo(0)(7 downto 4) := "1001";
    v_fifo(0)(two - 1 downto 0) := "11";
    v_heap(idx)(v_bits - 1 downto 0) := v_data;
    r := to_string(v_data) & ":" & to_string(v_fifo(0)) & to_string(v_fifo(1))
         & to_string(v_fifo(2)) & ":" & to_string(v_heap(1));
    deallocate(v_heap);
  end procedure;
begin
  process
    variable r5 : string(1 to 5 + 1 + 24 + 1 + 8);
    variable r3 : string(1 to 3 + 1 + 24 + 1 + 8);
  begin
    expect(3, 5, r5);
    assert r5 = "01010:100100110001010100101000:00001010"
      report "FAIL five: " & r5 severity failure;
    expect(4, 3, r3);
    assert r3 = "010:100100110000010100001000:00000010"
      report "FAIL three: " & r3 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_runtime_slice_image ====
-- IEEE 1076-2008 8.5, 5.3.2.4, 16.8.2: TO_STRING of a slice whose bounds
-- are known only when the subprogram runs, of a variable of static length
-- and of an element of a designated array (the UVVM fifo/queue shape
-- `to_string(h(1)(nn - 1 downto 0))`). The image has the slice's elements
-- from its left bound. nvc 1.23.1 PASS; Vivado xsim 2025.2.1 rejects the
-- slice of the designated element with a "downto"/"to" direction error
-- (the element subtype is 7 downto 0).
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_runtime_slice_image is
end entity;

architecture t of bf_uvvm_runtime_slice_image is
  type t_fifo is array (natural range <>) of std_logic_vector(7 downto 0);
  type t_fifo_ptr is access t_fifo;

  procedure p(constant n : in natural; variable r1, r2, r3 : out string) is
    variable nn : natural := n;
    variable w : std_logic_vector(7 downto 0) := "10110011";
    variable b : bit_vector(0 to 7) := "01100101";
    variable h : t_fifo_ptr := new t_fifo'(0 to 2 => x"00");
  begin
    r1 := to_string(w(nn - 1 downto 0));
    r2 := to_string(b(nn - 2 to nn + 2));
    h(1) := "0101Z1HL";
    r3 := to_string(h(1)(nn - 1 downto 0));
    deallocate(h);
  end procedure;
begin
  process
    variable r1, r2, r3 : string(1 to 5);
  begin
    p(5, r1, r2, r3);
    assert r1 = "10011" report "FAIL variable slice: " & r1 severity failure;
    assert r2 = "00101" report "FAIL ascending slice: " & r2 severity failure;
    assert r3 = "1Z1HL" report "FAIL designated element slice: " & r3 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_runtime_slice_of_static_value ====
-- A variable whose bounds are known only at run time is assigned a slice,
-- with run-time bounds, of an object of static length (IEEE 1076-2008
-- 10.6.2.1, 8.5): the slice's length is checked and its elements assigned
-- by position. UVVM bfm_common_pkg normalize_and_check:
-- v_normalized_value := a_value(a_target'length - 1 downto 0), with a
-- static-length value and a target of run-time length. The design has an
-- access type of an unconstrained array, so run-time-bounded objects are
-- held as shaped objects.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee; use ieee.std_logic_1164.all;
package bf_uvvm_runtime_slice_of_static_value_pkg is
  type t_iv_ptr is access integer_vector;
  function norm(constant value : std_logic_vector; constant target : std_logic_vector) return std_logic_vector;
end package;
package body bf_uvvm_runtime_slice_of_static_value_pkg is
  function norm(constant value : std_logic_vector; constant target : std_logic_vector) return std_logic_vector is
    alias a_value  : std_logic_vector(value'length - 1 downto 0) is value;
    alias a_target : std_logic_vector(target'length - 1 downto 0) is target;
    variable r : std_logic_vector(target'length - 1 downto 0);
  begin
    if a_value'length > a_target'length then
      r := a_value(a_target'length - 1 downto 0);
    elsif a_value'length = a_target'length then
      r := a_value;
    else
      r := (others => '0');
      r(a_value'length - 1 downto 0) := a_value;
    end if;
    return r;
  end function;
end package body;
library ieee; use ieee.std_logic_1164.all; use work.bf_uvvm_runtime_slice_of_static_value_pkg.all;
entity bf_uvvm_runtime_slice_of_static_value is end entity;
architecture t of bf_uvvm_runtime_slice_of_static_value is
  signal vv : natural := 8;
  impure function mk(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '0');
  begin
    return r;
  end function;
begin
  process
    variable d : std_logic_vector(7 downto 0);
  begin
    wait for 1 ns;
    d := norm(x"1A5", mk(vv));
    assert d = x"A5" report "FAIL wide" severity failure;
    d := norm(x"5", mk(vv));
    assert d = x"05" report "FAIL narrow" severity failure;
    report "PASS"; wait;
  end process;
end architecture;


-- ==== bf_uvvm_runtime_slice_target_runtime_value ====
-- A slice of a run-time-bounded variable, with run-time bounds, is assigned a
-- value whose length is known only at run time (IEEE 1076-2008 10.6.2.1,
-- 8.5): the lengths are checked, then the elements are assigned by
-- position. UVVM bfm_common_pkg normalize_and_check:
-- v_normalized_value(a_value'length - 1 downto 0) := a_value, with value and
-- target both of run-time length. The design has an access type of an
-- unconstrained array, so run-time-bounded objects are held as shaped
-- objects.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee; use ieee.std_logic_1164.all;
package bf_uvvm_runtime_slice_target_runtime_value_pkg is
  type t_iv_ptr is access integer_vector;
  function norm(constant value : std_logic_vector; constant target : std_logic_vector) return std_logic_vector;
end package;
package body bf_uvvm_runtime_slice_target_runtime_value_pkg is
  function norm(constant value : std_logic_vector; constant target : std_logic_vector) return std_logic_vector is
    alias a_value  : std_logic_vector(value'length - 1 downto 0) is value;
    alias a_target : std_logic_vector(target'length - 1 downto 0) is target;
    variable r : std_logic_vector(target'length - 1 downto 0);
  begin
    if a_value'length > a_target'length then
      r := a_value(a_target'length - 1 downto 0);
    elsif a_value'length = a_target'length then
      r := a_value;
    else
      r := (others => '0');
      r(a_value'length - 1 downto 0) := a_value;
    end if;
    return r;
  end function;
end package body;
library ieee; use ieee.std_logic_1164.all; use work.bf_uvvm_runtime_slice_target_runtime_value_pkg.all;
entity bf_uvvm_runtime_slice_target_runtime_value is end entity;
architecture t of bf_uvvm_runtime_slice_target_runtime_value is
  signal vv : natural := 8;
  impure function mk(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '0');
  begin
    r(0) := '1';
    return r;
  end function;
begin
  process
    variable d : std_logic_vector(7 downto 0);
  begin
    wait for 1 ns;
    d := norm(mk(vv - 4), mk(vv));
    assert d = x"01" report "FAIL narrow dyn" severity failure;
    d := norm(mk(vv + 4), mk(vv));
    assert d = x"01" report "FAIL wide dyn" severity failure;
    report "PASS"; wait;
  end process;
end architecture;


-- ==== bf_uvvm_scalar_constant_from_signal_formal ====
-- A constant's value is that of its initial value expression when the
-- declaration is elaborated (IEEE 1076-2008 6.4.2.2, 14.4.2.5): a scalar
-- constant of a subprogram initialized from a signal formal keeps the value
-- the signal had at the call, though the signal changes before the constant
-- is read. UVVM methods_pkg gen_pulse: constant C_INIT_VALUE : std_logic :=
-- target; ... target <= C_INIT_VALUE; (irqc_demo_tb's reset never ended).
-- The same for a vector constant whose index range is the formal's
-- (`std_logic_vector(target'range)`, 16.2.3): the formal's actual gives its
-- direction (4.2.2.2).
-- nvc 1.23.1 and xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;
entity bf_uvvm_scalar_constant_from_signal_formal is end entity;
architecture t of bf_uvvm_scalar_constant_from_signal_formal is
  signal arst : std_logic := '0';
  signal flag : boolean := false;
  signal b : bit := '1';
  signal v : std_logic_vector(3 downto 0) := "0101";
  signal w : std_logic_vector(0 to 2) := "110";
  procedure pulse(signal target : inout std_logic; constant d : time) is
    constant C_INIT_VALUE : std_logic := target;
  begin
    target <= '1';
    wait for d;
    target <= C_INIT_VALUE;
    wait for 0 ns;
  end procedure;
  procedure pulse(signal target : inout boolean; constant d : time) is
    constant C_INIT_VALUE : boolean := target;
  begin
    target <= not target;
    wait for d;
    target <= C_INIT_VALUE;
    wait for 0 ns;
  end procedure;
  procedure pulse(signal target : inout bit; constant d : time) is
    constant C_INIT_VALUE : bit := not target;
  begin
    target <= '0';
    wait for d;
    target <= not C_INIT_VALUE;
    wait for 0 ns;
  end procedure;
  procedure pulse(signal target : inout std_logic_vector; constant d : time) is
    constant C_INIT_VALUE : std_logic_vector(target'range) := target;
  begin
    target <= (target'range => '1');
    wait for d;
    target <= C_INIT_VALUE;
    wait for 0 ns;
  end procedure;
begin
  process begin
    pulse(arst, 10 ns);
    assert arst = '0' report "FAIL std_logic " & std_logic'image(arst) severity failure;
    pulse(flag, 10 ns);
    assert not flag report "FAIL boolean" severity failure;
    pulse(b, 10 ns);
    assert b = '1' report "FAIL bit" severity failure;
    arst <= 'H';
    wait for 1 ns;
    pulse(arst, 5 ns);
    assert arst = 'H' report "FAIL std_logic H " & std_logic'image(arst) severity failure;
    pulse(v, 10 ns);
    assert v = "0101" report "FAIL vector " & to_string(v) severity failure;
    pulse(w, 10 ns);
    assert w = "110" report "FAIL ascending vector " & to_string(w) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_sibling_method_from_nested_subprogram ====
-- A subprogram declared in a protected type's method calls a sibling method
-- without a prefix: the call runs on the object the enclosing method runs on
-- (IEEE 1076-2008 5.6.2, 12.1), each shared variable its own object. UVVM generic_sb_pkg check_received -> check_received_instance ->
-- get_pending_count reads the private priv_entered_cnt(instance).
-- nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
package bf_uvvm_sibling_method_pkg is
  constant C_MAX : natural := 4;
  type t_sb is protected
    procedure add(constant instance : in integer);
    procedure check(constant instance : in integer; constant v : in integer);
    impure function get_pending_count(constant instance : in integer) return integer;
    impure function doubled(constant instance : in integer) return integer;
  end protected;
end package;

package body bf_uvvm_sibling_method_pkg is
  type t_sb is protected body
    variable priv_entered_cnt : integer_vector(0 to C_MAX) := (others => -1);
    variable priv_count       : integer_vector(0 to C_MAX) := (others => 0);

    procedure add(constant instance : in integer) is
    begin
      if priv_entered_cnt(instance) = -1 then
        priv_entered_cnt(instance) := 0;
      end if;
      priv_entered_cnt(instance) := priv_entered_cnt(instance) + 1;
      priv_count(instance) := priv_count(instance) + 1;
    end procedure;

    impure function get_pending_count(constant instance : in integer) return integer is
    begin
      if priv_entered_cnt(instance) = -1 then
        return -1;
      else
        return priv_count(instance);
      end if;
    end function;

    procedure check(constant instance : in integer; constant v : in integer) is
      procedure check_instance(constant instance_num : in integer) is
        variable v_matched : boolean := false;
      begin
        for i in 1 to get_pending_count(instance_num) loop
          if i = v then
            v_matched := true;
            priv_count(instance_num) := priv_count(instance_num) - 1;
            exit;
          end if;
        end loop;
        assert v_matched report "FAIL no match" severity failure;
      end procedure;
    begin
      check_instance(instance);
    end procedure;

    impure function doubled(constant instance : in integer) return integer is
      impure function twice return integer is
      begin
        return 2 * get_pending_count(instance);
      end function;
    begin
      return twice;
    end function;
  end protected body;
end package body;

use work.bf_uvvm_sibling_method_pkg.all;
entity bf_uvvm_sibling_method_from_nested_subprogram is
end entity;

architecture t of bf_uvvm_sibling_method_from_nested_subprogram is
  shared variable sb : t_sb;
  shared variable sb2 : t_sb;
begin
  process
  begin
    sb.add(1);
    sb.add(1);
    assert sb.doubled(1) = 4 report "FAIL doubled " & integer'image(sb.doubled(1)) severity failure;
    sb.check(1, 2);
    assert sb.get_pending_count(1) = 1 report "FAIL shared count" severity failure;
    assert sb.get_pending_count(2) = -1 report "FAIL untouched instance" severity failure;
    sb2.add(3);
    sb2.check(3, 1);
    assert sb2.get_pending_count(3) = 0 report "FAIL second count" severity failure;
    assert sb2.doubled(3) = 0 report "FAIL second doubled" severity failure;
    assert sb2.get_pending_count(1) = -1 report "FAIL second object shares state" severity failure;
    assert sb.get_pending_count(3) = -1 report "FAIL objects shared state" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_signal_actual_multidimensional_element ====
-- IEEE 1076-2008 4.2.2.3, 6.5.7.1, 8.4, 6.6.2: the actual of a signal-class
-- formal is a static signal name, so an element of a two-dimensional signal
-- with static indices qualifies, written directly or through an alias of
-- that element; the procedure drives and reads only that element. The UVVM
-- VVC shape: `alias vvc_transaction_info_trigger : std_logic is
-- global_uart_vvc_transaction_trigger(GC_CHANNEL, GC_INSTANCE_IDX)` passed
-- to set_global_vvc_transaction_info's signal formal.
library ieee;
use ieee.std_logic_1164.all;

package bf_uvvm_md_signal_pkg is
  type t_channel is (RX, TX);
  type t_trigger_array is array (t_channel range <>, natural range <>) of std_logic;
  signal triggers : t_trigger_array(RX to TX, 0 to 2) := (others => (others => 'L'));
  procedure pulse(signal trigger : inout std_logic; variable before : out std_logic);
end package;

package body bf_uvvm_md_signal_pkg is
  procedure pulse(signal trigger : inout std_logic; variable before : out std_logic) is
  begin
    before := trigger;
    trigger <= '1';
    wait for 0 ns;
    trigger <= 'Z';
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_md_signal_pkg.all;
entity bf_uvvm_md_signal_vvc is
  generic (GC_CHANNEL : t_channel; GC_INSTANCE_IDX : natural);
end entity;

architecture t of bf_uvvm_md_signal_vvc is
  alias trigger : std_logic is triggers(GC_CHANNEL, GC_INSTANCE_IDX);
begin
  process
    variable before : std_logic;
  begin
    wait for GC_INSTANCE_IDX * 1 ns;
    pulse(trigger, before);
    assert before = 'L' report "FAIL vvc read before" severity failure;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_md_signal_pkg.all;
entity bf_uvvm_signal_actual_multidimensional_element is
end entity;

architecture t of bf_uvvm_signal_actual_multidimensional_element is
  type t_bit_matrix is array (natural range <>, natural range <>) of bit;
  signal m : t_bit_matrix(0 to 1, 0 to 2) := (others => (others => '0'));
  procedure set(signal x : inout bit) is
  begin
    x <= not x;
  end procedure;
begin
  u0 : entity work.bf_uvvm_md_signal_vvc generic map (GC_CHANNEL => TX, GC_INSTANCE_IDX => 2);
  u1 : entity work.bf_uvvm_md_signal_vvc generic map (GC_CHANNEL => RX, GC_INSTANCE_IDX => 1);
  process
    variable rose : boolean := false;
  begin
    set(m(1, 2));
    wait for 0 ns;
    assert m(1, 2) = '1' and m(0, 2) = '0' and m(1, 1) = '0' report "FAIL direct element" severity failure;
    wait until triggers(RX, 1) = '1' for 5 ns;
    assert triggers(RX, 1) = '1' and triggers(TX, 2) = 'L' report "FAIL u1 pulse" severity failure;
    wait until triggers(TX, 2) = '1' for 5 ns;
    assert triggers(TX, 2) = '1' and triggers(RX, 1) = 'Z' report "FAIL u0 pulse" severity failure;
    wait for 1 ns;
    assert triggers(TX, 2) = 'Z' and triggers(RX, 0) = 'L' and triggers(TX, 1) = 'L'
      report "FAIL untouched triggers" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_signal_formal_actual_range ====
-- IEEE 1076-2019 4.2.2.3, 4.2.2.2: a signal formal of an unconstrained
-- array type denotes its actual signal, index range included; passed on as
-- the actual of a constant formal, that formal takes the signal's range.
-- UVVM sbi_bfm_pkg sbi_write passes its `signal addr : inout unsigned` to
-- bfm_common_pkg normalize_and_check(value, target : unsigned) (target'length);
-- fsim failed to lower the call (FSIM-ELAB-HIR-001, FSIM-ELAB-VHARRAYATTR-001).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_uvvm_signal_formal_actual_range_pkg is
  impure function norm(constant value  : in std_logic_vector;
                       constant target : in std_logic_vector) return std_logic_vector;
  impure function norm(constant value  : in unsigned;
                       constant target : in unsigned) return unsigned;
  procedure bfm_write(constant addr_value : in unsigned;
                      signal addr         : inout unsigned);
end package;

package body bf_uvvm_signal_formal_actual_range_pkg is
  impure function norm(constant value  : in std_logic_vector;
                       constant target : in std_logic_vector) return std_logic_vector is
    alias a_value : std_logic_vector(value'length - 1 downto 0) is value;
    variable v    : std_logic_vector(target'length - 1 downto 0) := (others => '0');
  begin
    v(a_value'length - 1 downto 0) := a_value;
    return v;
  end function;

  impure function norm(constant value  : in unsigned;
                       constant target : in unsigned) return unsigned is
  begin
    return unsigned(norm(std_logic_vector(value), std_logic_vector(target)));
  end function;

  procedure bfm_write(constant addr_value : in unsigned;
                      signal addr         : inout unsigned) is
    variable v_addr : unsigned(addr'length - 1 downto 0) := norm(addr_value, addr);
  begin
    assert addr'left = 4 and addr'right = 1
      report "FAIL range " & integer'image(addr'left) & " "
        & integer'image(addr'right)
      severity failure;
    addr <= v_addr;
    wait for 1 ns;
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_signal_formal_actual_range_pkg.all;

entity bf_uvvm_signal_formal_actual_range is
end entity;

architecture test of bf_uvvm_signal_formal_actual_range is
  signal addr : unsigned(4 downto 1) := (others => '0');
begin
  process
    procedure local_write(constant v : in natural) is
    begin
      bfm_write(to_unsigned(v, 3), addr);
    end procedure;
  begin
    local_write(5);
    assert addr = "0101" report "FAIL addr" severity failure;
    bfm_write(to_unsigned(9, 4), addr);
    assert addr = "1001" report "FAIL addr 2" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_signal_init_string_function ====
-- A signal's initial value is the value of its default expression, evaluated
-- when the declaration is elaborated (IEEE 1076-2008 6.4.2.3, 14.4.2.5); here
-- a call of a function returning STRING, and of one returning a record of a
-- resolved subtype whose body copies a slice of its unconstrained STRING
-- formal into a record element (10.6.2.1). UVVM td_target_support_pkg:
-- signal CLOCK_GENERATOR_VVCT : t_vvc_target_record :=
-- set_vvc_target_defaults(C_VVC_NAME).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
package bf_uvvm_signal_init_string_function_p is
  type t_target_unresolved is record
    trigger : std_logic;
    name    : string(1 to 8);
    index   : integer;
  end record;
  constant C_TARGET_DEFAULT : t_target_unresolved :=
    (trigger => 'L', name => (others => '?'), index => -1);
  type t_target_drivers is array (natural range <>) of t_target_unresolved;
  function resolved(drivers : t_target_drivers) return t_target_unresolved;
  subtype t_target is resolved t_target_unresolved;
  function target_defaults(name : string) return t_target;
  function padded(name : string) return string;
end package;

package body bf_uvvm_signal_init_string_function_p is
  function resolved(drivers : t_target_drivers) return t_target_unresolved is
  begin
    return drivers(drivers'low);
  end function;

  function target_defaults(name : string) return t_target is
    variable v_rec : t_target := C_TARGET_DEFAULT;
  begin
    v_rec.name                   := (others => NUL);
    v_rec.name(1 to name'length) := name;
    return v_rec;
  end function;

  function padded(name : string) return string is
    variable r : string(1 to 8) := (others => '.');
  begin
    r(1 to name'length) := name;
    return r;
  end function;
end package body;

use work.bf_uvvm_signal_init_string_function_p.all;
package bf_uvvm_signal_init_string_function_vvc is
  constant C_VVC_NAME : string := "CLK_VVC";
  signal VVCT  : t_target := target_defaults(C_VVC_NAME);
  signal TAG_TEXT : string(1 to 8) := padded("ab");
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_uvvm_signal_init_string_function_p.all;
use work.bf_uvvm_signal_init_string_function_vvc.all;
entity bf_uvvm_signal_init_string_function is
end entity;

architecture t of bf_uvvm_signal_init_string_function is
  signal local_text : string(1 to 8) := padded("xyz");
begin
  process
  begin
    assert VVCT.name(1 to 7) = C_VVC_NAME and VVCT.name(8) = NUL
      and VVCT.index = -1 and VVCT.trigger = 'L'
      report "FAIL: record initializer" severity failure;
    assert TAG_TEXT = "ab......" report "FAIL: package STRING initializer" severity failure;
    assert local_text = "xyz....." report "FAIL: architecture STRING initializer" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_static_index_outside_range_unevaluated ====
-- An index outside the index range of its prefix is an error only when the
-- name is evaluated (IEEE 1076-2008 8.4). Here a subprogram is called with
-- the actual NO_ALERT, whose position lies below the range NOTE to ERROR of
-- the indexed arrays, and indexes them only under `if l /= NO_ALERT`: of a
-- formal, of a record formal and of an object an access value designates,
-- with one-bit (BOOLEAN) and wider (NATURAL) elements. UVVM
-- hierarchy_linked_list_pkg alert: v_current_ptr.element_data
-- .alert_level_print(alert_level).
-- nvc 1.23.1: PASS. Vivado xsim 2025.2.1: xelab aborts (std::logic_error).
entity bf_uvvm_static_index_outside_range_unevaluated is end entity;
architecture t of bf_uvvm_static_index_outside_range_unevaluated is
  type t_level is (NO_ALERT, NOTE, WARNING, ERROR);
  type t_print is array (NOTE to t_level'right) of boolean;
  type t_counts is array (NOTE to t_level'right) of natural;
  type t_rec is record
    name : string;
    print : t_print;
    counts : t_counts;
  end record;
  type t_ptr is access t_rec;
  function shown(l : t_level; p : t_print) return boolean is
  begin
    if l /= NO_ALERT then
      return p(l);
    end if;
    return false;
  end function;
  function shown_rec(l : t_level; r : t_rec) return boolean is
  begin
    if l /= NO_ALERT then
      return r.print(l);
    end if;
    return false;
  end function;
  procedure shown_ptr(l : t_level; variable p : inout t_ptr; b : out boolean; n : out natural) is
  begin
    b := false;
    n := 99;
    if l /= NO_ALERT then
      b := p.print(l);
      n := p.counts(l);
      p.counts(l) := p.counts(l) + 1;
    end if;
  end procedure;
begin
  process
    variable p : t_print := (false, true, true);
    variable r : t_rec(name(1 to 3)) := ("abc", (true, false, true), (others => 0));
    variable a : t_ptr := new t_rec'("abcd", (true, true, false), (4, 5, 6));
    variable b : boolean;
    variable n : natural;
  begin
    assert shown(ERROR, p) and not shown(NOTE, p) and not shown(NO_ALERT, p)
      report "FAIL plain" severity failure;
    assert shown_rec(ERROR, r) and not shown_rec(WARNING, r) and not shown_rec(NO_ALERT, r)
      report "FAIL record" severity failure;
    shown_ptr(WARNING, a, b, n);
    assert b and n = 5 report "FAIL access warning" severity failure;
    shown_ptr(ERROR, a, b, n);
    assert not b and n = 6 report "FAIL access error" severity failure;
    shown_ptr(NO_ALERT, a, b, n);
    assert not b and n = 99 and a.counts = (4, 6, 7) report "FAIL access no_alert" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
