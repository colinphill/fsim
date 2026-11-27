-- fsim: top=vhdl_string_type_conversion_string(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.6: STRING is closely related to itself; a type
-- conversion to the unconstrained STRING of a STRING value is that value,
-- with the operand's bounds, as an assignment source, a report message and
-- an operand. Values verified on Vivado xsim 2025.2.1.
entity vhdl_string_type_conversion_string is
end entity;

architecture test of vhdl_string_type_conversion_string is
begin
  process
    variable cs : string(1 to 1) := "q";
    variable s : string(1 to 1);
    variable n : string(1 to 3) := "abc";
  begin
    s := string(cs);
    assert s = "q" report "s = " & s severity failure;
    report string(n);
    report string(n(1 to 2));
    assert string(n) & "d" = "abcd" severity failure;
    assert string(n(2 to 3)) = "bc" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
