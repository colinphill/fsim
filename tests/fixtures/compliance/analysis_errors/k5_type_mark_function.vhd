-- fsim-expect: FSIM-VHDL-NAME-006 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.3: a type mark denotes a type or a subtype; the type
-- mark of S denotes the function F.
entity k5_type_mark_function is
end entity;

architecture a of k5_type_mark_function is
  function f return integer is
  begin
    return 1;
  end function;
  subtype s is f;
begin
end architecture;
