-- SPDX-License-Identifier: Apache-2.0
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
