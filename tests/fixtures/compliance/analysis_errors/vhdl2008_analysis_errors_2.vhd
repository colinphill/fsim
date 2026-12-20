-- fsim-expect: FSIM-VHDL-SEM-132 std=2008 lines=25-41
-- fsim-expect: FSIM-VHDL-NAME-009 std=2008 lines=44-66
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=69-81
-- fsim-expect: FSIM-VHDL-NAME-009 std=2008 lines=84-99
-- fsim-expect: FSIM-VHDL-ATTR-001 std=2008 lines=102-112
-- fsim-expect: FSIM-VHDL-ATTR-001 std=2008 lines=115-125
-- fsim-expect: FSIM-VHDL-NAME-010 std=2008 lines=128-147
-- fsim-expect: FSIM-VHDL-CONV-001 std=2008 lines=150-163
-- fsim-expect: FSIM-VHDL-SEM-132 std=2008 lines=166-183
-- fsim-expect: FSIM-VHDL-ASSOC-003 std=2008 lines=186-203
-- fsim-expect: FSIM-VHDL-NAME-007 std=2008 lines=206-220
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=223-237
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=240-255
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 once lines=258-271
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 once lines=274-287
-- fsim-expect: FSIM-VHDL-TYPE-007 std=2008 once lines=290-310
-- fsim-expect: FSIM-VHDL-SEM-118 std=2008 lines=313-328
-- fsim-expect: FSIM-VHDL-SEM-118 std=2008 lines=331-342
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=345-364
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=367-392
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== bf_others_assignment_unconstrained_formal ====
-- IEEE 1076-2019 9.3.3.3 e): an array aggregate with an others choice is the
-- value of an assignment only when the target's subtype is fully constrained
-- or the target is a slice name. The formal x is of the unconstrained
-- STD_LOGIC_VECTOR. nvc 1.23.1 rejects it at analysis; Vivado xsim 2025.2.1
-- accepts it.
library ieee;
use ieee.std_logic_1164.all;
entity bf_others_assignment_unconstrained_formal is
end entity;

architecture a of bf_others_assignment_unconstrained_formal is
  procedure p(signal x : out std_logic_vector) is
  begin
    x <= (others => '1');
  end procedure;
begin
end architecture;

-- ==== k3_expanded_object_no_element ====
-- IEEE 1076-2008 8.3: in WORK.P.S.E the prefix WORK.P.S denotes the signal S
-- of package P, an object of a record type, so the suffix E is the simple
-- name of an element of that record type. REC has no element E.
package k3_expanded_object_pkg is
  type rec is record
    a : integer;
  end record;
  signal s : rec;
end package;

entity k3_expanded_object_no_element is
end entity;

architecture a of k3_expanded_object_no_element is
begin
  process
    variable v : integer;
  begin
    v := work.k3_expanded_object_pkg.s.a;
    v := work.k3_expanded_object_pkg.s.e;
    wait;
  end process;
end architecture;

-- ==== k3_user_guard_not_boolean ====
-- IEEE 1076-2008 11.6: the signal GUARD of a guarded assignment is a block's
-- implicit GUARD or an explicitly declared signal of type BOOLEAN. The user
-- signal GUARD here is of type BIT; the implied name GUARD is no condition,
-- so the condition operator ?? (9.2.9) does not convert it.
entity k3_user_guard_not_boolean is
end entity;

architecture a of k3_user_guard_not_boolean is
  signal guard : bit := '0';
  signal d, q : integer := 0;
begin
  q <= guarded d;
end architecture;

-- ==== k5_array_object_selected ====
-- IEEE 1076-2019 8.3: a suffix selecting from an object names an element of
-- its record type; an array object has no elements a suffix selects.
entity k5_array_object_selected is
end entity;

architecture a of k5_array_object_selected is
begin
  process
    type flags is array (1 to 2) of boolean;
    variable f : flags;
    variable b : boolean;
  begin
    b := f.first;
    wait;
  end process;
end architecture;

-- ==== k5_attribute_specification_class ====
-- IEEE 1076-2019 7.2: each entity designator of an attribute specification
-- denotes a named entity of the specification's entity class.
entity k5_attribute_specification_class is
end entity;

architecture a of k5_attribute_specification_class is
  attribute note : string;
  constant width : integer := 8;
  attribute note of width : signal is "not a signal";
begin
end architecture;

-- ==== k5_attribute_value_type ====
-- IEEE 1076-2019 7.2: the value of an attribute specification has the type
-- of the attribute declaration's type mark.
entity k5_attribute_value_type is
end entity;

architecture a of k5_attribute_value_type is
  attribute depth : integer;
  signal s : bit;
  attribute depth of s : signal is true;
begin
end architecture;

-- ==== k5_construct_expanded_name_outside ====
-- IEEE 1076-2019 8.3: an expanded name whose prefix denotes a process is
-- allowed only within that process.
entity k5_construct_expanded_name_outside is
end entity;

architecture a of k5_construct_expanded_name_outside is
  signal s : integer;
begin
  inner : process
    variable count : integer := 0;
  begin
    wait;
  end process;

  outer : process
  begin
    s <= inner.count;
    wait;
  end process;
end architecture;

-- ==== k5_conversion_two_operands ====
-- IEEE 1076-2019 9.3.6: a type conversion has exactly one operand.
entity k5_conversion_two_operands is
end entity;

architecture a of k5_conversion_two_operands is
begin
  process
    variable r : real := 1.0;
    variable i : integer;
  begin
    i := integer(r, r);
    wait;
  end process;
end architecture;

-- ==== k5_others_aggregate_unconstrained_dereference ====
-- IEEE 1076-2008 9.3.3.3 e): an array aggregate with an others choice is the
-- value of an assignment only when the target is a declared object of a fully
-- constrained array subtype or a slice name. The object an access value
-- designates (`p.all`, 8.3) whose access type designates an unconstrained
-- array subtype has neither. nvc 1.23.1 and Vivado xsim 2025.2.1 reject it.
entity k5_others_aggregate_unconstrained_dereference is
end entity;

architecture a of k5_others_aggregate_unconstrained_dereference is
  type bits_ptr is access bit_vector;
begin
  process
    variable p : bits_ptr := new bit_vector(7 downto 0);
  begin
    p.all := (others => '1');
    wait;
  end process;
end architecture;

-- ==== k5_others_aggregate_unconstrained_formal ====
-- IEEE 1076-2019 9.3.3.3: an array aggregate with an others choice is the
-- actual only of a formal of a fully constrained array subtype.
entity k5_others_aggregate_unconstrained_formal is
end entity;

architecture a of k5_others_aggregate_unconstrained_formal is
  function count(v : bit_vector) return natural is
  begin
    return v'length;
  end function;
begin
  process
    variable n : natural;
  begin
    n := count((others => '1'));
    wait;
  end process;
end architecture;

-- ==== k5_type_mark_as_value ====
-- IEEE 1076-2019 9.1: the only names allowed as primaries denote objects,
-- values or attributes that yield values; a subtype mark is none of them.
entity k5_type_mark_as_value is
end entity;

architecture a of k5_type_mark_as_value is
  subtype small is integer range 0 to 7;
begin
  process
    variable v : integer;
  begin
    v := small + 1;
    wait;
  end process;
end architecture;

-- ==== m29_std_env_selected_call_profile ====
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

-- ==== m29_std_env_selected_procedure_value ====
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

-- ==== m44_psl_declaration_vector_boolean ====
-- A PSL Boolean is a VHDL condition (IEEE 1850-2010 5.1.2, IEEE 1076-2019
-- 9.2.9): a std_logic_vector is no BOOLEAN, and the condition operator does
-- not apply to it (gate BD2 wave m44 F-K-V123; formerly FSIM-VHDL-PSL-012).
library ieee;
use ieee.std_logic_1164.all;

entity m44_psl_declaration_vector_boolean is
end entity;

architecture test of m44_psl_declaration_vector_boolean is
  signal vector_value : std_logic_vector(3 downto 0);
  -- psl boolean vector_sample is vector_value;
begin
end architecture;

-- ==== m44_psl_declaration_vector_clock ====
-- A PSL clock expression is a Boolean (IEEE 1850-2010 5.1.2, 6.1.1.1), a VHDL
-- condition (IEEE 1076-2019 9.2.9): a std_logic_vector is none (gate BD2
-- wave m44 F-K-V123; formerly FSIM-VHDL-PSL-011).
library ieee;
use ieee.std_logic_1164.all;

entity m44_psl_declaration_vector_clock is
end entity;

architecture test of m44_psl_declaration_vector_clock is
  signal vector_value : std_logic_vector(3 downto 0);
  -- psl property invalid_clock is always true @ vector_value;
begin
end architecture;

-- ==== m45_conversion_attribute_prefix ====
-- IEEE 1076-2008 and 2019 8.1: prefix ::= name | function_call. A type
-- conversion (9.3.6) is neither, so `bit_vector(u)'length` is no attribute
-- name (F-K-V181, owner 11-28). Vivado xsim 2025.2.1 accepts it, which is
-- an extension. fsim rejected it only at elaboration (FSIM-ELAB-HIR-001).
entity m45_conversion_attribute_prefix is
end entity;

architecture test of m45_conversion_attribute_prefix is
  type bits is array (natural range <>) of bit;
  function conv_length(x : integer) return natural is
    variable u : bits(1 to x + 2);
  begin
    return bit_vector(u)'length;
  end function;
begin
  p : process
  begin
    report integer'image(conv_length(4));
    wait;
  end process;
end architecture;

-- ==== vhdl_attribute_specification_architecture_in_block ====
-- IEEE 1076-2019 7.2: an attribute specification for an attribute of a
-- design unit appears immediately within the declarative part of that
-- design unit. A block statement's declarative part is not the
-- architecture's, so the specification of the architecture written there
-- is an error.
entity vhdl_attribute_specification_architecture_in_block is
end entity;

architecture a of vhdl_attribute_specification_architecture_in_block is
  attribute r : integer;
begin
  blk : block
    attribute r of a : architecture is 10;
  begin
  end block;
end architecture;

-- ==== vhdl_attribute_specification_local_package_self ====
-- IEEE 1076-2019 7.2, 4.7: a package declared in a package is a
-- declarative item of that design unit, not a design unit. An attribute
-- specification of entity class package written inside the local package
-- and naming it is not written in the declarative part of the package
-- design unit it names: the design unit holding it is the outer package.
package vhdl_attribute_specification_local_package_self is
  attribute r : integer;
  package lp is
    constant c : integer := 1;
    attribute r of lp : package is 5;
  end package;
end package;

-- ==== vhdl_base_attribute_design_type ====
-- IEEE 1076-2008 16.2.2, 12.3: P.NATURAL'BASE denotes the base type of the
-- package's own integer type NATURAL, not INTEGER, so P.NATURAL'BASE'LOW is
-- no value of INTEGER and INTEGER'IMAGE has no interpretation for it (12.5).
package vhdl_base_attribute_design_type_pkg is
  type natural is range 5 to 10;
end package;

use work.vhdl_base_attribute_design_type_pkg;

entity vhdl_base_attribute_design_type is
end entity;

architecture a of vhdl_base_attribute_design_type is
begin
  process
  begin
    report integer'image(vhdl_base_attribute_design_type_pkg.natural'base'low);
    wait;
  end process;
end architecture;

-- ==== vhdl_function_integer_array_rejects_physical_literals_batch59 ====
-- IEEE 1076-2008 9.3.3: physical literals retain their nominal scalar type
-- and cannot supply INTEGER elements in a function-result aggregate.
entity vhdl_function_integer_array_rejects_physical_literals_batch59 is
end entity;

architecture test of vhdl_function_integer_array_rejects_physical_literals_batch59 is
    type integer_array_t is array (integer range <>) of integer;
    type distance_t is range 0 to 1000 units
        mm;
        cm = 10 mm;
    end units;

    function wrong_time_row return integer_array_t is
    begin
        return (1 ns, 2 ns);
    end function;

    function wrong_custom_physical_row return integer_array_t is
    begin
        return (3 mm, 4 cm);
    end function;

    constant bad_time_values : integer_array_t := wrong_time_row;
    constant bad_custom_values : integer_array_t := wrong_custom_physical_row;
begin
end architecture;
