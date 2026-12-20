-- fsim-expect: FSIM-VHDL-SEM-099 std=2008 lines=12-29
-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008 lines=32-41
-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008 lines=44-54
-- fsim-expect: FSIM-VHDL-NAME-006 std=2008 lines=57-69
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 once lines=72-82
-- fsim-expect: FSIM-VHDL-NAME-006 std=2008 once lines=85-97
-- fsim-expect: FSIM-VHDL-NAME-011 std=2008 once lines=100-110
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 7 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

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
