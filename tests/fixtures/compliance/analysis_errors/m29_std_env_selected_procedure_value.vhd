-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.5, 8.3, 12.5: the selected name STD.ENV.STOP denotes
-- the procedure STOP; a procedure name denotes no value, so the relation
-- has no interpretation. Resolved as any call, not by the name's spelling.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-724).
entity m29_std_env_selected_procedure_value is
end entity;

architecture test of m29_std_env_selected_procedure_value is
begin
  process
    variable b : boolean;
  begin
    b := std.env.stop = 0;
    wait;
  end process;
end architecture;
