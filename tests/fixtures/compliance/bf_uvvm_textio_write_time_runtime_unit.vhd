-- fsim: top=bf_uvvm_textio_write_time_runtime_unit(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- STD.TEXTIO WRITE (L, VALUE: TIME, JUSTIFIED, FIELD, UNIT) and TO_STRING
-- (VALUE: TIME; UNIT: TIME) write VALUE in the unit of TIME whose value UNIT
-- has (IEEE 1076-2008 16.4, 5.2.6), also when UNIT is known only at run
-- time. UVVM methods_pkg: write(v_value_line, value, right, 0, v_time_unit)
-- with v_time_unit := get_time_unit(exp).
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 ignores UNIT in TO_STRING and fails
-- "FAIL to_string" (as in bf_uvvm_time_to_string_constant_unit).
use std.textio.all;
entity bf_uvvm_textio_write_time_runtime_unit is
end entity;
architecture t of bf_uvvm_textio_write_time_runtime_unit is
  function get_time_unit(constant value : time) return time is
  begin
    if value mod 1 ns = 0 ns then return ns; elsif value mod 1 ps = 0 ps then return ps; else return fs; end if;
  end function;
begin
  process
    variable l : line;
    variable u : time;
    variable value : time := 1500 ps;
  begin
    u := get_time_unit(value);
    write(l, value, right, 0, u);
    assert l.all = "1500 ps" report "FAIL '" & l.all & "'" severity failure;
    deallocate(l);
    value := 3 ns; u := get_time_unit(value);
    write(l, value, right, 0, u);
    assert l.all = "3 ns" report "FAIL '" & l.all & "'" severity failure;
    assert to_string(value, u) = "3 ns" report "FAIL to_string" severity failure;
    value := 7 fs; u := get_time_unit(value);
    assert to_string(value, u) = "7 fs" report "FAIL to_string fs" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
