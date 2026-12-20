-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=11-25
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=28-42
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=45-62
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=65-79
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=82-101
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2019 lines=104-121
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 6 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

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
