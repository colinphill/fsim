-- fsim-expect: FSIM-VHDL-NAME-006 std=2008 once
-- SPDX-License-Identifier: Apache-2.0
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
