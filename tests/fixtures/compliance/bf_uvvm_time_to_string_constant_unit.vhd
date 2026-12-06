-- fsim: top=bf_uvvm_time_to_string_constant_unit(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- TO_STRING (VALUE: TIME; UNIT: TIME) formats VALUE in the unit of TIME
-- whose value UNIT has (IEEE 1076-2008 5.2.6: "The value of this parameter
-- shall be equal to one of the units declared as part of the declaration of
-- type TIME"); so does TEXTIO WRITE of a TIME (16.4). A constant names the
-- unit as well as the unit name does, and so does any TIME value equal to a
-- unit (1000 ps is NS). UVVM methods_pkg alert(): to_string(now,
-- C_LOG_TIME_BASE) with constant C_LOG_TIME_BASE : time := ns.
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 ignores UNIT (it writes every value
-- in its resolution, "15000 ps" for to_string(now, ns)); fsim follows 5.2.6.
use std.textio.all;
package bf_uvvm_time_to_string_constant_unit_p is
  constant C_LOG_TIME_BASE : time := ns;
  constant C_PS_BASE       : time := 1000 fs;
  procedure stamp(variable r : out string);
end package;

package body bf_uvvm_time_to_string_constant_unit_p is
  procedure stamp(variable r : out string) is
  begin
    r := to_string(now, C_LOG_TIME_BASE);
  end procedure;
end package body;

use std.textio.all;
use work.bf_uvvm_time_to_string_constant_unit_p.all;
entity bf_uvvm_time_to_string_constant_unit is
end entity;

architecture t of bf_uvvm_time_to_string_constant_unit is
begin
  process
    variable s : string(1 to 5);
    variable l : line;
  begin
    wait for 15 ns;
    assert to_string(now, ns) = "15 ns" report "FAIL: unit name" severity failure;
    assert to_string(now, C_LOG_TIME_BASE) = "15 ns"
      report "FAIL: constant unit [" & to_string(now, C_LOG_TIME_BASE) & "]" severity failure;
    assert to_string(now, C_PS_BASE) = "15000 ps"
      report "FAIL: unit by value [" & to_string(now, C_PS_BASE) & "]" severity failure;
    assert to_string(2500 ps, C_LOG_TIME_BASE) = "2.5 ns"
      report "FAIL: fraction [" & to_string(2500 ps, C_LOG_TIME_BASE) & "]" severity failure;
    stamp(s);
    assert s = "15 ns" report "FAIL: in a procedure [" & s & "]" severity failure;
    write(l, now, left, 0, C_PS_BASE);
    assert l.all = "15000 ps" report "FAIL: textio write [" & l.all & "]" severity failure;
    deallocate(l);
    report "PASS";
    wait;
  end process;
end architecture;
