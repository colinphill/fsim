-- fsim: top=bf_uvvm_shared_record_slice_of_concatenation(a) std=2008 compat=legacy-unprotected-shared-variable
-- SPDX-License-Identifier: Apache-2.0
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
