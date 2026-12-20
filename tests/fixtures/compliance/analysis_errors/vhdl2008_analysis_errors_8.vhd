-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=25-33
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=36-44
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=47-55
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=58-66
-- fsim-expect: FSIM-VHDL-SEM-099 std=2008 lines=69-86
-- fsim-expect: FSIM-VHDL-SEM-099 std=2008 lines=89-104
-- fsim-expect: FSIM-VHDL-SEM-099 std=2008 lines=107-124
-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008 lines=127-136
-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008 lines=139-149
-- fsim-expect: FSIM-VHDL-NAME-006 std=2008 lines=152-164
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 once lines=167-177
-- fsim-expect: FSIM-VHDL-NAME-006 std=2008 once lines=180-192
-- fsim-expect: FSIM-VHDL-NAME-011 std=2008 once lines=195-205
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 line=215 lines=208-218
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 line=237 lines=221-241
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 line=252 lines=244-256
-- fsim-expect: FSIM-VHDL-NAME-002 std=2008 line=272 lines=259-274
-- fsim-expect: FSIM-VHDL-NAME-003 std=2008 line=285 lines=277-287
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 line=295 lines=290-299
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 line=307 lines=302-309
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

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

-- ==== vhdl_attribute_specification_designator_not_attribute ====
-- IEEE 1076-2019 7.2: the attribute designator of an attribute
-- specification denotes an attribute declaration visible at the
-- specification. Here the use clause makes the constant k of the package
-- visible, and no attribute k is declared: k denotes no attribute.
package vhdl_attribute_specification_designator_not_attribute_pkg is
  constant k : integer := 1;
end package;

use work.vhdl_attribute_specification_designator_not_attribute_pkg.all;

entity vhdl_attribute_specification_designator_not_attribute is
end entity;

architecture a of vhdl_attribute_specification_designator_not_attribute is
  signal s : bit;
  attribute k of s : signal is 1;
begin
end architecture;

-- ==== vhdl_index_constraint_constrained_array_type ====
-- IEEE 1076-2008 5.3.2.2, 6.3: an index constraint follows only a type mark
-- of an unconstrained array type; FIXED_T is a constrained array type.
entity vhdl_index_constraint_constrained_array_type is
end entity;

architecture a of vhdl_index_constraint_constrained_array_type is
    type fixed_t is array (3 downto 0) of bit;
    subtype half_t is fixed_t(1 downto 0);
begin
end architecture;

-- ==== vhdl_index_constraint_scalar_type ====
-- IEEE 1076-2008 5.3.2.2, 6.3: an index constraint follows only a type mark
-- of an array type (or of an access type designating one); INT is an
-- integer type, constrained by a range constraint.
entity vhdl_index_constraint_scalar_type is
end entity;

architecture a of vhdl_index_constraint_scalar_type is
    type int is range 0 to 9;
    subtype s is int(0 to 3);
begin
end architecture;

-- ==== vhdl_own_unit_name_type_mark ====
-- IEEE 1076-2019 12.3, 12.4 a): the name of a design unit is visible from
-- after its reserved word `is` and its immediate scope encloses the unit, so
-- in entity NATURAL the name NATURAL denotes the entity: STD.STANDARD's
-- subtype NATURAL, only potentially visible through the implicit use clause,
-- is hidden by that homograph, and the type mark denotes no type (6.3).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 refuse it.
entity natural is
end entity;

architecture a of natural is
  signal s : natural;
begin
end architecture;

-- ==== vhdl_range_bound_undeclared_once ====
-- IEEE 1076-2008 12.3: the bound NO_SUCH_BOUND of the integer type
-- definition has no visible declaration; the one name is reported once,
-- though the type's range is kept both in its declaration's subtype
-- indication and in its type definition.
entity vhdl_range_bound_undeclared_once is
end entity;

architecture a of vhdl_range_bound_undeclared_once is
  type t is range 0 to no_such_bound;
begin
end architecture;

-- ==== vhdl_subtype_type_mark_function_once ====
-- IEEE 1076-2008 6.3: the type mark of the subtype declaration S denotes the
-- function F, no type or subtype; reported once.
entity vhdl_subtype_type_mark_function_once is
end entity;

architecture a of vhdl_subtype_type_mark_function_once is
  function f return integer is
  begin
    return 1;
  end function;
  subtype s is f;
begin
end architecture;

-- ==== vhdl_subtype_type_mark_reported_once ====
-- IEEE 1076-2008 6.3: the type mark of the subtype declaration S denotes the
-- constant C, an object. The one written type mark is reported once, though
-- the subtype declaration's indication is also its type definition's base.
entity vhdl_subtype_type_mark_reported_once is
end entity;

architecture a of vhdl_subtype_type_mark_reported_once is
  constant c : integer := 1;
  subtype s is c;
begin
end architecture;

-- ==== n01_undeclared_call_in_uncalled_subprogram ====
-- IEEE 1076-2019 12.3/12.4: every name is resolved at analysis, whether or not the subprogram is ever called.
-- Expected: FSIM-VHDL-NAME-001 at line 9 (no visible declaration of "no_such_function").
entity n01 is
end entity;
architecture a of n01 is
  function never_called(x : integer) return integer is
  begin
    return no_such_function(x);
  end function;
begin
end architecture;

-- ==== n02_process_use_scope ====
-- IEEE 1076-2019 12.4: a use clause in a process declarative part makes names visible only in that process.
-- Expected: FSIM-VHDL-NAME-001 at line 18 (sibling process p2 does not see KP).
package pk is
  constant KP : integer := 3;
end package;
entity n02 is
end entity;
architecture a of n02 is
begin
  p1 : process
    use work.pk.all;
    variable v : integer := KP;
  begin
    wait;
  end process;
  p2 : process
    variable w : integer := KP;
  begin
    wait;
  end process;
end architecture;

-- ==== n03_use_effective_after ====
-- IEEE 1076-2019 12.4: a use clause has effect only after it in the declarative part.
-- Expected: FSIM-VHDL-NAME-001 at line 10 (KQ used before the use clause).
package pq is
  constant KQ : integer := 3;
end package;
entity n03 is
end entity;
architecture a of n03 is
  constant before : integer := KQ;
  use work.pq.all;
  constant late : integer := KQ;
begin
end architecture;

-- ==== n04_ambiguous ====
-- IEEE 1076-2019 12.4: two use-visible homographs that are not overloadable hide each other.
-- Expected: FSIM-VHDL-NAME-002 at line 15 (K is potentially visible from p1 and p2).
package p1 is
  constant K : integer := 1;
end package;
package p2 is
  constant K : integer := 2;
end package;
use work.p1.all;
use work.p2.all;
entity n04a is
end entity;
architecture a of n04a is
  constant c : integer := K;
begin
end architecture;

-- ==== n06_expanded_missing ====
-- IEEE 1076-2019 8.3: the selected name work.p1.missing has no such declaration in p1.
-- Expected: FSIM-VHDL-NAME-003 at line 10.
package p1_c8 is
  constant K : integer := 1;
end package;
entity n06a is
end entity;
architecture a of n06a is
  constant c : integer := work.p1_c8.missing;
begin
end architecture;

-- ==== n07_visible_after_declaration ====
-- IEEE 1076-2019 12.3: a declaration is visible only after its end (self-reference in its initializer is not visible).
-- Expected: FSIM-VHDL-NAME-001 at line 7 (c uses itself) and line 8 (d uses later e).
entity n07 is
end entity;
architecture a of n07 is
  constant c : integer := c + 1;
  constant d : integer := e;
  constant e : integer := 1;
begin
end architecture;

-- ==== n10_ieee_without_library_clause ====
-- IEEE 1076-2019 13.2: only STD and WORK are implicitly visible library logical names; IEEE needs a library clause.
-- Expected: FSIM-VHDL-NAME-001 at line 7 (no visible declaration of "ieee").
entity n10 is
end entity;
architecture a of n10 is
  signal s : ieee.std_logic_1164.std_logic;
begin
end architecture;
