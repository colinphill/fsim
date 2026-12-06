-- fsim: top=bf_uvvm_shared_record_string_runtime_slice(t) std=2008 compat=legacy-unprotected-shared-variable
-- SPDX-License-Identifier: Apache-2.0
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
