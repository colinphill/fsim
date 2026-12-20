-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=15-37
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=40-57
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=60-76
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=79-95
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=98-112
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=115-129
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=132-149
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=152-166
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=169-188
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=191-208
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 10 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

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

-- ==== t54_interface_array_private_ordering ====
-- IEEE 1076-2019 5.8.8: an array interface type has the ordering operators
-- only when it denotes a scalar array type; the element part of VEC is a
-- private incomplete type (5.8.2), so "<" has no interpretation.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2019
package t54 is
  generic (type vec is array (natural range <>) of type is private);
  function smaller (l, r : vec) return boolean;
end package;
package body t54 is
  function smaller (l, r : vec) return boolean is
  begin
    return l < r;
  end function;
end package body;

-- ==== t55_interface_array_two_dimensional_concatenation ====
-- IEEE 1076-2019 5.8.8: concatenation is implicitly defined only for an
-- array interface type that denotes a one-dimensional array; MATRIX has
-- two index parts.
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2019
package t55 is
  generic (type matrix is array (natural range <>, natural range <>) of type is (<>));
  function joined (l, r : matrix) return matrix;
end package;
package body t55 is
  function joined (l, r : matrix) return matrix is
  begin
    return l & r;
  end function;
end package body;

-- ==== t57_anonymous_type_returned_as_integer ====
-- IEEE 1076-2019 6.5.2, 5.8.5, 12.5: the formal VALUE written with an
-- unspecified type indication has an anonymous type of its own (the type
-- of the formal generic type 6.5.2 adds), not INTEGER, so a return
-- statement of an INTEGER function cannot return it. Vivado xsim 2025.2.1
-- rejects it at analysis (VRFC 10-1471; its xelab stops with SIGSEGV on
-- every subprogram with an unspecified-type parameter, so only analysis
-- results are compared).
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2019
entity t57 is
end entity;
architecture rtl of t57 is
  function same(value : type is range <>) return integer is
  begin
    return value;
  end function;
begin
end architecture;

-- ==== t58_anonymous_port_assigned_to_integer ====
-- IEEE 1076-2019 6.5.2, 5.8.5, 10.5.2.1: the port A written with an
-- unspecified type indication has an anonymous type of its own, so it
-- cannot be the value assigned to the INTEGER port R (12.5).
-- Vivado xsim 2025.2.1 rejects it at analysis (VRFC 10-1471).
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2019
entity t58 is
  port (
    a : in type is range <>;
    r : out integer);
end entity;
architecture rtl of t58 is
begin
  r <= a;
end architecture;

-- ==== t59_anonymous_actual_of_integer_formal ====
-- IEEE 1076-2019 6.5.2, 4.2.2.1, 12.5: the formal VALUE has an anonymous
-- integer type of its own, which is not the type INTEGER of the formal of
-- TWICE, so the call TWICE(VALUE) has no interpretation.
-- Vivado xsim 2025.2.1 rejects it at analysis (VRFC 10-1471).
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2019
entity t59 is
end entity;
architecture rtl of t59 is
  function twice(n : integer) return integer is
  begin
    return 2 * n;
  end function;
  procedure increment(variable value : inout type is range <>) is
    variable result : integer;
  begin
    result := twice(value);
  end procedure;
begin
end architecture;

-- ==== t60_anonymous_identifier_list_two_types ====
-- IEEE 1076-2019 6.4.2.1, 6.5.2: an interface declaration with an
-- identifier list is a sequence of single declarations, so LEFT and RIGHT
-- each have an anonymous type of their own and "+" (5.8.5: of one integer
-- incomplete type) has no interpretation for the pair. Vivado xsim 2025.2.1
-- deviates here: it takes the identifier list as one type and accepts this
-- source at analysis (it rejects the separate declarations
-- `left : type is range <>; right : type is range <>`, VRFC 10-724).
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2019
entity t60 is
end entity;
architecture rtl of t60 is
  function pair(left, right : type is range <>) return integer is
  begin
    return integer(left + right);
  end function;
begin
end architecture;
