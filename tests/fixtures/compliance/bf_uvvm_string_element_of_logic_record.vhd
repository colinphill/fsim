-- fsim: top=bf_uvvm_string_element_of_logic_record(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A STRING element of a record that also has STD_LOGIC_VECTOR elements takes
-- the value of a function call whose result length is known only when the
-- call is evaluated (IEEE 1076-2008 10.6.2.1, 4.2.2.2). UVVM
-- td_target_support_pkg: shared_vvc_cmd.proc_call := pad_string(proc_call,
-- NUL, shared_vvc_cmd.proc_call'length), proc_call built with textio.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use std.textio.all;
entity bf_uvvm_string_element_of_logic_record is
end entity;
architecture t of bf_uvvm_string_element_of_logic_record is
  type t_cmd is record
    proc_call : string(1 to 30);
    n         : integer;
    data      : std_logic_vector(7 downto 0);
  end record;
  constant C_DEFAULT : t_cmd := ((others => NUL), 0, (others => '0'));
  function pad_string(val : string; char : character; width : natural)
    return string is
    constant C_VAL : string(1 to val'length) := val;
    variable v     : string(1 to maximum(1, width));
  begin
    if width <= C_VAL'length then
      return C_VAL(1 to width);
    end if;
    v := (others => char);
    v(1 to C_VAL'length) := C_VAL;
    return v;
  end function;
  impure function img(x : integer) return string is
    variable l : line;
  begin
    write(l, x);
    return l.all;
  end function;
  signal vv : integer := 7;
begin
  process
    variable cmd : t_cmd := C_DEFAULT;
    procedure set_fields(constant proc_call : in string) is
    begin
      cmd := C_DEFAULT;
      cmd.proc_call := pad_string(proc_call, NUL, cmd.proc_call'length);
      cmd.data := x"C3";
    end procedure;
    procedure xmit(signal s : in integer) is
      constant C_PROC_CALL : string := "xmit(" & img(s) & ")";
    begin
      set_fields(C_PROC_CALL);
    end procedure;
  begin
    xmit(vv);
    assert cmd.proc_call(1 to 8) = "xmit(7)" & NUL
      report "FAIL proc_call " & cmd.proc_call(1 to 7) severity failure;
    assert cmd.data = x"C3" report "FAIL data" severity failure;
    vv <= 12345;
    wait for 1 ns;
    xmit(vv);
    assert cmd.proc_call(1 to 12) = "xmit(12345)" & NUL
      report "FAIL proc_call 2" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
