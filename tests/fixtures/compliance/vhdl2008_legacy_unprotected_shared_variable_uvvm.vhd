-- fsim: top=bf_shared_string_report_tb(a) top=bf_uvvm_alias_of_multidimensional_element(t) top=bf_uvvm_indexed_element_member_copy_out(t) top=bf_uvvm_legacy_shared_elab_read(t) top=bf_uvvm_range_attribute_slice(t) top=bf_uvvm_shared_default_parameter_init(t) top=bf_uvvm_shared_record_slice_of_concatenation(a) top=bf_uvvm_shared_record_string_runtime_slice(t) top=bf_uvvm_shared_variable_package_order(t) std=2008 compat=legacy-unprotected-shared-variable
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 9 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_shared_string_variable_report ====
-- IEEE 1076-2008 6.4.2.4, 10.3, 16.3 (gate BF found issue): an unprotected
-- shared variable of the predefined STRING type (the legacy form UVVM uses)
-- is a STRING value wherever it is named: a report expression of it alone
-- or concatenated, and its value after an element assignment.
package bf_shared_string_pkg is
  shared variable txt : string(1 to 5) := "empty";
end package bf_shared_string_pkg;

use work.bf_shared_string_pkg.all;
entity bf_shared_string_report_tb is
end entity bf_shared_string_report_tb;

architecture a of bf_shared_string_report_tb is
begin
  process
  begin
    report txt;
    report "txt=" & txt & ".";
    txt(2) := 'X';
    assert txt = "eXpty" report "FAIL element assignment" severity failure;
    assert txt'length = 5 report "FAIL length" severity failure;
    report "PASS";
    wait;
  end process;
end architecture a;


-- ==== bf_uvvm_alias_of_multidimensional_element ====
-- IEEE 1076-2008 6.6.2: an object alias of an element of an object denotes
-- that element, so a name whose prefix is the alias denotes the corresponding
-- part of the element, read or written, and the alias is of the object's
-- class (a variable-class actual through an alias of a variable element,
-- 6.5.7.1). Here the elements are of two-dimensional arrays (8.4) indexed by
-- the instance's generics: the UVVM VVC configuration shape
-- (`alias vvc_config : t_vvc_config is shared_vvc_config(GC_CHANNEL,
-- GC_INSTANCE_IDX)`). nvc 1.23.1 (--relaxed) PASS; Vivado xsim 2025.2.1 PASS.
package bf_uvvm_md_alias_pkg is
  type t_bfm is record
    bits : natural;
    stop : natural;
  end record;
  type t_cfg is record
    bfm : t_bfm;
    delay : natural;
  end record;
  type t_channel is (RX, TX);
  type t_cfg_array is array (t_channel range <>, natural range <>) of t_cfg;
  shared variable cfgs : t_cfg_array(RX to TX, 0 to 2) := (others => (others => ((8, 1), 0)));
  type t_bit_matrix is array (t_channel range <>, natural range <>) of bit;
  signal triggers : t_bit_matrix(RX to TX, 0 to 2) := (others => (others => '0'));
  procedure ctor(variable cfg : inout t_cfg; constant d : natural);
end package;

package body bf_uvvm_md_alias_pkg is
  procedure ctor(variable cfg : inout t_cfg; constant d : natural) is
  begin
    cfg.delay := d;
  end procedure;
end package body;

use work.bf_uvvm_md_alias_pkg.all;
entity bf_uvvm_md_alias_vvc is
  generic (CH : t_channel; IDX : natural);
end entity;

architecture t of bf_uvvm_md_alias_vvc is
  alias cfg : t_cfg is cfgs(CH, IDX);
  alias trigger : bit is triggers(CH, IDX);
begin
  process
  begin
    ctor(cfg, 5 + IDX);
    cfg.bfm.bits := cfg.bfm.stop + 6 + IDX;
    trigger <= '1';
    wait;
  end process;
end architecture;

use work.bf_uvvm_md_alias_pkg.all;
entity bf_uvvm_alias_of_multidimensional_element is
end entity;

architecture t of bf_uvvm_alias_of_multidimensional_element is
begin
  u0 : entity work.bf_uvvm_md_alias_vvc generic map (CH => TX, IDX => 2);
  u1 : entity work.bf_uvvm_md_alias_vvc generic map (CH => RX, IDX => 1);
  process
    type t_int_matrix is array (natural range <>, natural range <>) of integer;
    variable m : t_int_matrix(0 to 1, 0 to 2) := (others => (others => 0));
    alias e : integer is m(1, 2);
    procedure bump(variable v : inout integer) is
    begin
      v := v + 10;
    end procedure;
  begin
    e := 4;
    bump(e);
    assert m(1, 2) = 14 and e = 14 report "FAIL local alias" severity failure;
    assert m(0, 2) = 0 and m(1, 1) = 0 report "FAIL local untouched" severity failure;
    wait for 1 ns;
    assert cfgs(TX, 2).delay = 7 and cfgs(TX, 2).bfm.bits = 9 report "FAIL u0 config" severity failure;
    assert cfgs(RX, 1).delay = 6 and cfgs(RX, 1).bfm.bits = 8 report "FAIL u1 config" severity failure;
    assert cfgs(RX, 0).delay = 0 and cfgs(RX, 0).bfm.bits = 8 report "FAIL untouched config" severity failure;
    assert triggers(TX, 2) = '1' and triggers(RX, 1) = '1' report "FAIL triggers" severity failure;
    assert triggers(RX, 2) = '0' and triggers(TX, 1) = '0' report "FAIL untouched triggers" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_indexed_element_member_copy_out ====
-- A record element of an array element as the actual of an inout formal: the
-- element at a static index, at a run-time index, and through an alias of an
-- element of a shared variable at a generic index; the formal's value is copied
-- back to that element only (IEEE 1076-2008 4.2.2.2, 6.6.2, 8.3, 8.4; UVVM
-- sbi_vvc disable_log_msg(..., vvc_config.msg_id_panel, ...)).
-- nvc 1.23.1 (--relaxed) and xsim 2025.2.1: PASS.
package bf_uvvm_indexed_element_member_copy_out_pkg is
  type t_msg_id is (ID_A, ID_B, ID_C);
  type t_panel is array (t_msg_id) of boolean;
  type t_config is record
    count : natural;
    panel : t_panel;
  end record;
  type t_config_array is array (natural range <>) of t_config;
  shared variable shared_config : t_config_array(0 to 2) := (others => (0, (others => true)));
  procedure disable(constant id : in t_msg_id; variable panel : inout t_panel);
end package;
package body bf_uvvm_indexed_element_member_copy_out_pkg is
  procedure disable(constant id : in t_msg_id; variable panel : inout t_panel) is
  begin
    panel(id) := false;
  end procedure;
end package body;
use work.bf_uvvm_indexed_element_member_copy_out_pkg.all;
entity bf_uvvm_indexed_element_member_copy_out is
  generic (GC_INSTANCE_IDX : natural := 1);
end entity;
architecture t of bf_uvvm_indexed_element_member_copy_out is
  type t_r is record
    a : natural;
    n : natural;
  end record;
  type t_ra is array (natural range <>) of t_r;
  procedure bump(variable x : inout natural) is
  begin
    x := x + 5;
  end procedure;
  alias vvc_config : t_config is shared_config(GC_INSTANCE_IDX);
begin
  process
    variable v : t_ra(0 to 3) := (others => (0, 0));
    variable i : natural := 2;
  begin
    bump(v(1).n);
    bump(v(i).a);
    i := 3;
    bump(v(i).n);
    bump(v(i).n);
    assert v(1).n = 5 and v(1).a = 0 and v(2).a = 5 and v(2).n = 0
      and v(3).n = 10 and v(3).a = 0 and v(0) = (0, 0)
      report "FAIL bump" severity failure;
    disable(ID_B, vvc_config.panel);
    disable(ID_C, shared_config(i - 3).panel);
    assert shared_config(1).panel = (true, false, true)
      and shared_config(0).panel = (true, true, false)
      and shared_config(2).panel = (true, true, true)
      and shared_config(1).count = 0
      report "FAIL disable" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_legacy_shared_elab_read ====
-- A legacy unprotected shared variable of a unit compiled with
-- legacy-unprotected-shared-variable keeps the VHDL-1993 rules: 1076-1993
-- 12.3 has no rule against reading a shared variable while a declarative item
-- is elaborated (the 1076-2000/2008/2019 14.4.1 rule is for protected shared
-- variables), so elaboration reads its initial value (owner 12-04). UVVM
-- (spec_cov_pkg, error_injection_slv) sizes a type and initializes process
-- variables this way. nvc 1.23.1 --relaxed and Vivado xsim 2025.2.1 pass
-- (both warn that the shared variable is not of a protected type).
package bf_uvvm_legacy_shared_elab_read_cfg is
  type t_cfg is record
    width : natural;
    seed  : integer;
  end record;
  type t_cfg_array is array (0 to 1) of t_cfg;
  shared variable cfg  : t_cfg       := (width => 4, seed => 7);
  shared variable cfgs : t_cfg_array := ((1, 2), (3, 5));
end package;

use work.bf_uvvm_legacy_shared_elab_read_cfg.all;
package bf_uvvm_legacy_shared_elab_read_p is
  type t_slots is array (0 to cfg.width - 1) of integer;
end package;

use work.bf_uvvm_legacy_shared_elab_read_cfg.all;
use work.bf_uvvm_legacy_shared_elab_read_p.all;
entity bf_uvvm_legacy_shared_elab_read is
end entity;

architecture t of bf_uvvm_legacy_shared_elab_read is
begin
  process
    variable slots : t_slots := (others => 0);
    variable seed  : integer := cfg.seed;
    variable copy  : t_cfg   := cfgs(1);
  begin
    assert slots'length = 4 report "FAIL: type bound" severity failure;
    assert seed = 7 report "FAIL: record element initializer" severity failure;
    assert copy.width = 3 and copy.seed = 5
      report "FAIL: indexed initializer" severity failure;
    -- A later write does not change what elaboration read.
    cfg.seed := 11;
    assert seed = 7 and cfg.seed = 11 report "FAIL: after write" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_range_attribute_slice ====
-- A slice whose discrete range is a range attribute (`a(r'RANGE)`,
-- `a(r'REVERSE_RANGE)`, IEEE 1076-2008 8.5): its index range and direction
-- are those of the range the attribute denotes, as a value and as a target,
-- of a variable, of a member of an array element selected by a static or a
-- run-time index, and through a STRING formal. UVVM methods_pkg
-- find_or_add_sync_flag: shared_flag_array(i).flag_name(flag_name'range).
-- nvc 1.23.1 (--relaxed, for the unprotected shared variable) and Vivado
-- xsim 2025.2.1 pass.
package bf_uvvm_range_attribute_slice_pkg is
  type t_flag is record
    flag_name : string(1 to 8);
    is_blocked : boolean;
  end record;
  type t_flags is array (natural range <>) of t_flag;
  constant C_DEF : t_flag := (flag_name => (others => NUL), is_blocked => false);
  shared variable shared_flags : t_flags(1 to 3) := (others => C_DEF);
  impure function find_or_add(name : string) return integer;
end package;
package body bf_uvvm_range_attribute_slice_pkg is
  impure function find_or_add(name : string) return integer is
    variable v_idx : integer := 0;
  begin
    for i in shared_flags'range loop
      if (shared_flags(i).flag_name = (shared_flags(i).flag_name'range => NUL)) then
        shared_flags(i).flag_name(name'range) := name;
      end if;
      if (shared_flags(i).flag_name(name'range) = name) then
        v_idx := i;
        exit;
      end if;
    end loop;
    return v_idx;
  end function;
end package body;
use work.bf_uvvm_range_attribute_slice_pkg.all;
entity bf_uvvm_range_attribute_slice is
end entity;
architecture t of bf_uvvm_range_attribute_slice is
begin
  process
    variable w : string(1 to 8) := "abcdefgh";
    variable d : bit_vector(7 downto 0) := "10110001";
    variable v : t_flags(1 to 3) := (others => C_DEF);
    variable i : natural := 2;
    constant nm : string(2 to 4) := "xyz";
    constant hi : bit_vector(7 downto 4) := "0000";
    constant lo : bit_vector(0 to 3) := "0000";
    variable a, b, c : integer;
  begin
    assert w(nm'range) = "bcd" report "FAIL read" severity failure;
    assert d(hi'range) = "1011" report "FAIL read downto" severity failure;
    assert d(lo'reverse_range) = "0001" report "FAIL reverse_range" severity failure;
    w(nm'range) := nm;
    assert w = "axyzefgh" report "FAIL write " & w severity failure;
    d(hi'range) := "0101";
    assert d = "01010001" report "FAIL write downto" severity failure;
    d(lo'reverse_range) := "1110";
    assert d = "01011110" report "FAIL write reverse_range" severity failure;
    v(2).flag_name(nm'range) := nm;
    assert v(2).flag_name(nm'range) = "xyz" report "FAIL static element" severity failure;
    v(i).flag_name(nm'range) := "pqr";
    assert v(i).flag_name(nm'range) = "pqr" report "FAIL run-time element" severity failure;
    assert v(i).flag_name(1 to 5) = NUL & "pqr" & NUL report "FAIL run-time element whole" severity failure;
    a := find_or_add("ab");
    b := find_or_add("cde");
    c := find_or_add("ab");
    assert a = 1 and b = 2 and c = 1
      report "FAIL find " & integer'image(a) & integer'image(b) & integer'image(c) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_shared_default_parameter_init ====
-- A signal's initial value is evaluated when its declaration is elaborated
-- (IEEE 1076-2008 14.4.2.5). Here it calls a function that calls a procedure
-- whose default parameter names a legacy unprotected shared variable of
-- another package, which was elaborated before (14.2): the read takes that
-- variable's initial value (owner 12-04, legacy elaboration reads). UVVM
-- vvc_methods_pkg: signal CLOCK_GENERATOR_VVCT := set_vvc_target_defaults(..),
-- whose log() defaults log_destination to shared_default_log_destination.
-- Both a package signal and an architecture signal.
-- nvc 1.23.1 (-a --relaxed) and Vivado xsim 2025.2.1 pass.
package bf_uvvm_shared_default_parameter_init_cfg is
  type t_dest is (CONSOLE_ONLY, CONSOLE_AND_LOG);
  shared variable shared_dest : t_dest := CONSOLE_AND_LOG;
end package;

use work.bf_uvvm_shared_default_parameter_init_cfg.all;
package bf_uvvm_shared_default_parameter_init_log is
  procedure note(constant msg : string; variable seen : out t_dest;
                 constant dest : in t_dest := shared_dest);
  impure function make(n : string) return integer;
end package;

package body bf_uvvm_shared_default_parameter_init_log is
  procedure note(constant msg : string; variable seen : out t_dest;
                 constant dest : in t_dest := shared_dest) is
  begin
    seen := dest;
  end procedure;

  impure function make(n : string) return integer is
    variable seen : t_dest;
  begin
    note(n, seen);
    return n'length * 10 + t_dest'pos(seen);
  end function;
end package body;

use work.bf_uvvm_shared_default_parameter_init_log.all;
package bf_uvvm_shared_default_parameter_init_vvc is
  signal PKG_S : integer := make("abc");
end package;

use work.bf_uvvm_shared_default_parameter_init_log.all;
use work.bf_uvvm_shared_default_parameter_init_vvc.all;
entity bf_uvvm_shared_default_parameter_init is
end entity;

architecture t of bf_uvvm_shared_default_parameter_init is
  signal arch_s : integer := make("de");
begin
  process
  begin
    assert PKG_S = 31 report "FAIL: package signal " & integer'image(PKG_S) severity failure;
    assert arch_s = 21 report "FAIL: architecture signal " & integer'image(arch_s) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_shared_record_slice_of_concatenation ====
-- A slice of a member of a shared variable, with run-time bounds, is assigned
-- a STRING formal whose actual is a concatenation of run-time length (IEEE
-- 1076-2008 10.6.2.1, 8.5): the lengths are checked, then the characters are
-- assigned by position. UVVM td_target_support_pkg
-- set_general_target_and_command_fields: shared_vvc_cmd.msg(1 to msg'length)
-- := msg, reached from a VVC procedure called with a concatenated message.
-- The design has an access type of an unconstrained array (shaped mode).
-- nvc 1.23.1 (--relaxed, for the unprotected shared variable) and Vivado
-- xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
package bf_uvvm_shared_record_slice_of_concatenation_pkg is
  type t_msg_id is (ID_A, ID_B, ID_C);
  type t_msg_id_panel is array (t_msg_id) of boolean;
  type t_op is (NO_OPERATION, TRANSMIT);
  type t_cmd is record
    data      : std_logic_vector(1023 downto 0);
    num_words : natural;
    operation : t_op;
    proc_call : string(1 to 300);
    msg       : string(1 to 300);
    cmd_idx   : natural;
    gen_ia    : integer_vector(0 to 1);
    timeout   : time;
    delay     : time;
    panel     : t_msg_id_panel;
  end record;
  constant C_DEFAULT : t_cmd := ((others => '0'), 1, NO_OPERATION, (others => NUL), (others => NUL), 0, (others => -1), 0 ns, 0 ns, (others => true));
  shared variable shared_cmd : t_cmd := C_DEFAULT;
  type t_ivp is access integer_vector;
  procedure set_fields(constant proc_call : in string; constant msg : in string; constant operation : in t_op);
  procedure transmit(constant data : in std_logic_vector; constant msg : in string);
end package;
package body bf_uvvm_shared_record_slice_of_concatenation_pkg is
  function pad_string(s : string; c : character; l : natural) return string is
    variable r : string(1 to l) := (others => c);
  begin
    r(1 to s'length) := s;
    return r;
  end function;
  procedure set_fields(constant proc_call : in string; constant msg : in string; constant operation : in t_op) is
  begin
    shared_cmd := C_DEFAULT;
    shared_cmd.proc_call := pad_string(proc_call, NUL, shared_cmd.proc_call'length);
    shared_cmd.msg := (others => NUL);
    shared_cmd.msg(1 to msg'length) := msg;
    shared_cmd.operation := operation;
  end procedure;
  procedure transmit(constant data : in std_logic_vector; constant msg : in string) is
    constant proc_name : string := "transmit";
  begin
    set_fields(proc_name, msg, TRANSMIT);
    shared_cmd.data(data'length - 1 downto 0) := data;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use std.textio.all;
use work.bf_uvvm_shared_record_slice_of_concatenation_pkg.all;
entity bf_uvvm_shared_record_slice_of_concatenation is end entity;
architecture a of bf_uvvm_shared_record_slice_of_concatenation is
  signal vv : integer := 42;
  impure function img(x : integer) return string is
    variable l : line;
  begin
    write(l, x);
    return "m" & l.all;
  end function;
begin
  process begin
    transmit(x"AA", img(vv));
    assert shared_cmd.msg(1 to 4) = "m42" & NUL report "FAIL 1" severity failure;
    transmit(x"55", "literal message");
    assert shared_cmd.msg(1 to 16) = "literal message" & NUL report "FAIL 2" severity failure;
    transmit(x"0F", "ab");
    assert shared_cmd.msg(1 to 3) = "ab" & NUL report "FAIL 3" severity failure;
    transmit(x"F0", img(vv + 1000) & " and " & img(vv));
    assert shared_cmd.msg(1 to 12) = "m1042 and m4" report "FAIL 4" severity failure;
    report "PASS"; wait;
  end process;
end architecture;


-- ==== bf_uvvm_shared_record_string_runtime_slice ====
-- A slice with run-time bounds of a STRING element of a shared variable is
-- assigned a value of run-time length (IEEE 1076-2008 10.6.2.1, 8.5): the
-- elements are assigned by position, and the lengths are checked when the
-- statement runs. UVVM td_target_support_pkg: shared_vvc_cmd.msg(1 to
-- msg'length) := msg. The shared variable is not of a protected type,
-- accepted under --vhdl-compatibility legacy-unprotected-shared-variable
-- (VHDL-93 semantics, 6.4.2.4).
-- nvc 1.23.1 (--relaxed) and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
package bf_uvvm_shared_record_string_runtime_slice_pkg is
  type t_cmd is record
    data : std_logic_vector(7 downto 0);
    msg  : string(1 to 12);
    n    : integer;
  end record;
  constant C_DEFAULT : t_cmd := ((others => '0'), (others => NUL), 0);
  shared variable shared_cmd : t_cmd := C_DEFAULT;
  procedure set_fields(constant msg : in string);
end package;
package body bf_uvvm_shared_record_string_runtime_slice_pkg is
  procedure set_fields(constant msg : in string) is
  begin
    shared_cmd := C_DEFAULT;
    shared_cmd.msg := (others => NUL);
    shared_cmd.msg(1 to msg'length) := msg;
    shared_cmd.n := msg'length;
  end procedure;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use std.textio.all;
use work.bf_uvvm_shared_record_string_runtime_slice_pkg.all;
entity bf_uvvm_shared_record_string_runtime_slice is
end entity;
architecture t of bf_uvvm_shared_record_string_runtime_slice is
  impure function img(x : integer) return string is
    variable l : line;
  begin
    write(l, x);
    return "m" & l.all;
  end function;
  signal vv : integer := 42;
begin
  process
  begin
    set_fields(img(vv));
    assert shared_cmd.msg(1 to 4) = "m42" & NUL and shared_cmd.n = 3
      report "FAIL a " & shared_cmd.msg(1 to 3) severity failure;
    vv <= 1234567;
    wait for 1 ns;
    set_fields(img(vv));
    assert shared_cmd.msg(1 to 9) = "m1234567" & NUL
      report "FAIL b " & shared_cmd.msg(1 to 8) severity failure;
    assert shared_cmd.data = x"00" report "FAIL data" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_shared_variable_package_order ====
-- A default parameter naming an unprotected shared variable of another
-- package (VHDL-1993 rule kept by --vhdl-compatibility
-- legacy-unprotected-shared-variable), read while a package signal's
-- initial value is evaluated (IEEE 1076-2008 14.4.2.5, 14.2): the other
-- package is elaborated first whatever the names' order (here the user's
-- sorts first). UVVM: shared_default_log_destination in adaptations_pkg read
-- by log()'s default while vvc_methods_pkg's VVCT signal is elaborated.
-- nvc 1.23.1 (-a --relaxed) and Vivado xsim 2025.2.1 pass.
package zz_bf_uvvm_svpo_config is
  shared variable shared_dest : integer := 7;
end package;

use work.zz_bf_uvvm_svpo_config.all;
package bf_uvvm_svpo_methods is
  impure function make(d : integer := shared_dest) return integer;
end package;

package body bf_uvvm_svpo_methods is
  impure function make(d : integer := shared_dest) return integer is
  begin
    return d * 3;
  end function;
end package body;

use work.bf_uvvm_svpo_methods.all;
package aa_bf_uvvm_svpo_user is
  signal S : integer := make;
end package;

use work.aa_bf_uvvm_svpo_user.all;
entity bf_uvvm_shared_variable_package_order is
end entity;

architecture t of bf_uvvm_shared_variable_package_order is
begin
  process
  begin
    assert S = 21 report "FAIL: initial value " & integer'image(S) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
