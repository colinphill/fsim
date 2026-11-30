-- fsim-expect: FSIM-ELAB-VHINIT-002 top=vhdl_variable_initializer_length_only_20261128 std=2008 only
-- fsim-expect-text: does not have the length of the object's subtype
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 6.4.2.3: the initial value of a variable of a
-- constrained array subtype has the subtype's length. The process whose
-- declaration is in error reports that error only, no second error.
-- Verified on Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_variable_initializer_length_only_20261128 is
end entity;

architecture sim of vhdl_variable_initializer_length_only_20261128 is
begin
  process is
    variable v : bit_vector(3 downto 0) := "101";
  begin
    report to_string(v);
    report "PASS";
    wait;
  end process;
end architecture;
