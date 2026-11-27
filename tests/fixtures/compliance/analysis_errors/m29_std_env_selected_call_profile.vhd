-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.5, 10.7, 12.5: FINISH of STD.ENV has the overloads
-- FINISH and FINISH (STATUS : INTEGER); no overload of the selected name
-- STD.ENV.FINISH accepts two actuals.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-2922).
entity m29_std_env_selected_call_profile is
end entity;

architecture test of m29_std_env_selected_call_profile is
begin
  process
  begin
    std.env.finish(1, 2);
    wait;
  end process;
end architecture;
