-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=11-19
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=22-30
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=33-41
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=44-52
-- fsim-expect: FSIM-VHDL-SEM-099 std=2008 lines=55-72
-- fsim-expect: FSIM-VHDL-SEM-099 std=2008 lines=75-90
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 6 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== t36_state_open_2008 ====
-- IEEE 1076-2008 16.3 (p. 265-267) has no FILE_OPEN_STATE; STATE_OPEN is not declared before IEEE 1076-2019 16.3 (p. 303).
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t36 is
end entity;
architecture a of t36 is
  constant a : boolean := state_open = state_open;
begin
end architecture;

-- ==== t37_state_type_2008 ====
-- IEEE 1076-2008 16.3 (p. 265-267) has no type FILE_OPEN_STATE (added by IEEE 1076-2019 16.3, p. 303).
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t37 is
end entity;
architecture a of t37 is
  constant a : file_open_state := file_open_state'left;
begin
end architecture;

-- ==== t38_file_origin_2008 ====
-- IEEE 1076-2008 16.3 (p. 265-267) has no FILE_ORIGIN_KIND or FILE_ORIGIN_BEGIN (added by IEEE 1076-2019 16.3, p. 303).
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t38 is
end entity;
architecture a of t38 is
  constant a : boolean := file_origin_begin = file_origin_begin;
begin
end architecture;

-- ==== t40_read_write_mode_2008 ====
-- IEEE 1076-2008 16.3 (p. 267): FILE_OPEN_KIND has only READ_MODE, WRITE_MODE, APPEND_MODE; READ_WRITE_MODE is added by IEEE 1076-2019 16.3 (p. 302).
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t40 is
end entity;
architecture a of t40 is
  constant a : file_open_kind := read_write_mode;
begin
end architecture;

-- ==== t64_architecture_name_hides_attribute ====
-- IEEE 1076-2008 12.2, 12.4 a): within a design unit the unit's simple name is
-- a homograph whose immediate scope encloses the place (an architecture
-- body's scope is the body; a primary unit's encloses its secondary units),
-- so a potentially visible declaration of the same designator is not made
-- directly visible. nvc 1.23.1 and Vivado xsim 2025.2.1 reject this unit.
-- Expected: FSIM-VHDL-SEM-099 (foo names the architecture, no attribute).
-- fsim-standard: 2008
package t64_p is
  attribute foo : boolean;
  constant bar : integer := 5;
  constant k : integer := 1;
end package;
use work.t64_p.all;
entity t64_e is end entity;
architecture foo of t64_e is
  attribute foo of foo : architecture is true;
begin
end architecture;

-- ==== t65_entity_name_hides_attribute ====
-- IEEE 1076-2008 12.2, 12.4 a): within a design unit the unit's simple name is
-- a homograph whose immediate scope encloses the place (an architecture
-- body's scope is the body; a primary unit's encloses its secondary units),
-- so a potentially visible declaration of the same designator is not made
-- directly visible. nvc 1.23.1 and Vivado xsim 2025.2.1 reject this unit.
-- Expected: FSIM-VHDL-SEM-099 (foo names the entity, no attribute).
-- fsim-standard: 2008
package t65_p is
  attribute foo : boolean;
  constant bar : integer := 5;
  constant k : integer := 1;
end package;
use work.t65_p.all;
entity foo is
  attribute foo of foo : entity is true;
end entity;
