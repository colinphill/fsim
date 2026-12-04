-- fsim: top=be_r5_vhdl_getenv_line_null(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.5.6, 5.4: GETENV returning LINE gives null when the
-- variable is not defined, and otherwise an access value designating a new
-- object holding the value; a conditional analysis identifier (24.2) is
-- defined and takes precedence over the environment. A LINE is an access
-- value (gate BE R5): the undefined form compares equal to null, so the
-- VHDL-2019 compliance test LCS-2016-006e line 30 holds. nvc 1.23.1 prints
-- PASS.
use std.env.all;
use std.textio.all;

entity be_r5_vhdl_getenv_line_null is
end entity;

architecture sim of be_r5_vhdl_getenv_line_null is
begin
  process
    variable value, other : line;
  begin
    value := getenv("FSIM_BE_R5_GETENV_NEVER_DEFINED_VARIABLE");
    assert value = null report "FAIL undefined not null" severity failure;
    assert getenv("FSIM_BE_R5_GETENV_NEVER_DEFINED_VARIABLE") = ""
      report "FAIL undefined string" severity failure;
    value := getenv("VHDL_VERSION");
    assert value /= null report "FAIL defined is null" severity failure;
    assert value.all = VHDL_VERSION
      report "FAIL defined value " & value.all severity failure;
    other := getenv("VHDL_VERSION");
    assert other /= value report "FAIL not a new object" severity failure;
    deallocate(value);
    assert value = null report "FAIL deallocate" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
