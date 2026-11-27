-- fsim-expect: FSIM-ELAB-GEN-016 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 11.8, 9.4.3 i): the condition of an if generate statement
-- is globally static; a call of an impure function is not.
entity vhdl_generate_condition_impure_function is
end entity;

architecture sim of vhdl_generate_condition_impure_function is
  impure function get_true return boolean is
  begin
    return true;
  end function;
begin
  g : if get_true generate
  end generate;
end architecture;
-- Vivado xsim 2025.2.1 (11-25): accepted with no diagnostic; lax against IEEE 1076-2008 11.8 and
-- 9.4.3 i). fsim follows the LRM.
