-- fsim-expect: FSIM-VHDL-CONV-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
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
