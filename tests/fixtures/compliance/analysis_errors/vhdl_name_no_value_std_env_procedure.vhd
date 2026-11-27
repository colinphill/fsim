-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.5, 4.2.1, 9.1, 12.5: STOP of STD.ENV is a procedure; its
-- name denotes no value, so the relation has no interpretation.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-724).
use std.env.all;

entity vhdl_name_no_value_std_env_procedure is
end entity;

architecture test of vhdl_name_no_value_std_env_procedure is
begin
  process
    variable b : boolean;
  begin
    b := stop = 0;
    wait;
  end process;
end architecture;
