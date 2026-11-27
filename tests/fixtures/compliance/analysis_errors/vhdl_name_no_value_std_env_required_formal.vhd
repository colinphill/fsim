-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.5.6, 9.3.4, 12.5: GETVHDLASSERTFORMAT of STD.ENV has
-- the formal LEVEL without a default; its name written without actuals is
-- no function call, so the relation has no interpretation.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3340).
use std.env.all;

entity vhdl_name_no_value_std_env_required_formal is
end entity;

architecture test of vhdl_name_no_value_std_env_required_formal is
begin
  process
  begin
    assert GetVhdlAssertFormat = "" report "format";
    wait;
  end process;
end architecture;
