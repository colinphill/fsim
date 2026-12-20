-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=9-31
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=34-51
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=54-70
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=73-89
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 4 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== k3_reflection_length_natural_assignment ====
-- IEEE 1076-2019 16.12: ARRAY_SUBTYPE_MIRROR_PT.LENGTH returns INDEX, an
-- integer type of its own (5.2.3.1). The call asm.length(1) (9.3.4, 5.6.2)
-- therefore has no interpretation of type NATURAL, a subtype of INTEGER, as
-- the variable assignment to K requires (10.6.2.1, 12.5).
use std.reflection.all;

entity k3_reflection_length_natural_assignment is
end entity;

architecture a of k3_reflection_length_natural_assignment is
  type arr_t is array (1 to 3) of integer;
begin
  process
    variable st  : subtype_mirror;
    variable asm : array_subtype_mirror;
    variable k   : natural;
  begin
    st := arr_t'reflect;
    asm := st.to_array;
    k := asm.length(1);
    wait;
  end process;
end architecture;

-- ==== k3_reflection_length_natural_initial ====
-- IEEE 1076-2019 16.12: ARRAY_SUBTYPE_MIRROR_PT.LENGTH returns INDEX, an
-- integer type of its own (5.2.3.1). The call asm.length(1) (9.3.4, 5.6.2)
-- therefore has no interpretation of type NATURAL, a subtype of INTEGER, as
-- the initial value of K requires (6.4.2.4, 12.5).
use std.reflection.all;

entity k3_reflection_length_natural_initial is
end entity;

architecture a of k3_reflection_length_natural_initial is
begin
  process
    variable asm : array_subtype_mirror;
    variable k   : natural := asm.length(1);
  begin
    wait;
  end process;
end architecture;

-- ==== m29_std_env_selected_directory_profile ====
-- IEEE 1076-2019 16.5.7, 10.7, 12.5: DIR_OPEN of STD.ENV takes a DIRECTORY,
-- a path and a status (procedure) or is a function of DIRECTORY and path
-- returning a status; the procedure call STD.ENV.DIR_OPEN(DIR, "fixture")
-- matches neither profile.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-8875).
entity m29_std_env_selected_directory_profile is
end entity;

architecture test of m29_std_env_selected_directory_profile is
begin
  process
    variable dir : std.env.directory;
  begin
    std.env.dir_open(dir, "fixture");
    wait;
  end process;
end architecture;

-- ==== vhdl_name_no_value_std_env_required_formal ====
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
