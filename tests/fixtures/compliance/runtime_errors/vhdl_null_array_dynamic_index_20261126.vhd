-- fsim-expect-run: top=vhdl_null_array_dynamic_index_20261126 std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 8.4, 5.2.1: the index range 5 to 2 of v is a
-- null range, to which no value belongs, so the index value 3 of v(i) is an
-- error when the indexed name is evaluated: at run time, after the report
-- "before" (the index is a variable's value). The value 3 lies between the
-- bounds, which a check by the bounds' minimum and maximum would accept.
-- Vivado xsim 2025.2.1 reports every index of a null array at elaboration
-- (VRFC 10-9239), whatever its value; the index is not a static expression
-- here, so the error is the run-time one (owner rule V69 option B).
entity vhdl_null_array_dynamic_index_20261126 is
end entity;

architecture test of vhdl_null_array_dynamic_index_20261126 is
begin
  process
    variable v : bit_vector(5 to 2);
    variable i : integer := 3;
    variable b : bit;
  begin
    report "before";
    b := v(i);
    report "after b=" & bit'image(b);
    wait;
  end process;
end architecture;
