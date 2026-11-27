-- fsim-expect: FSIM-VHDL-NAME-004 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3, 5.2.2.1: an enumeration literal is a parameterless
-- function returning its type; a parameterless function X returning that
-- type in the same declarative region is its homograph.
entity k5_enumeration_literal_function_homograph is
end entity;

architecture a of k5_enumeration_literal_function_homograph is
  type e is (x, y);
  function x return e is
  begin
    return y;
  end function;
begin
end architecture;
