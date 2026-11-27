-- fsim: top=vhdl_std_env_names_without_actuals_2019(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.4, 12.5, 16.5: a function name written without actuals
-- is a call when the function has no formal without a default: NOW and the
-- STD.ENV functions VHDL_VERSION and TOOL_NAME (no formals), a function all
-- of whose formals have defaults, and the overload without formals of an
-- overloaded function. GETVHDLASSERTFORMAT with its LEVEL actual is a call
-- as usual. Verified on Vivado xsim 2025.2.1.
use std.env.all;

entity vhdl_std_env_names_without_actuals_2019 is
end entity;

architecture test of vhdl_std_env_names_without_actuals_2019 is
  function g(x : integer := 3) return integer is
  begin
    return x;
  end function;
  function h return integer is
  begin
    return 5;
  end function;
  function h(x : integer) return integer is
  begin
    return x + 1;
  end function;
begin
  process
    variable b : boolean;
    variable t : time;
  begin
    wait for 2 ns;
    t := now;
    assert t = 2 ns report "now" severity failure;
    assert now = 2 ns report "now in a relation" severity failure;
    assert vhdl_version /= "" report "vhdl_version" severity failure;
    assert tool_name /= "" report "tool_name" severity failure;
    b := GetVhdlAssertFormat(note) = "" or GetVhdlAssertFormat(note) /= "";
    assert b report "GetVhdlAssertFormat(note)" severity failure;
    assert g = 3 report "all formals defaulted" severity failure;
    assert h = 5 report "overload without formals" severity failure;
    assert h(1) = 2 report "overload with a formal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
