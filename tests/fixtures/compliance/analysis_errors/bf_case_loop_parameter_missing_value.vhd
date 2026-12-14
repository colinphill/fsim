-- fsim-expect: FSIM-ELAB-VHDLCASE-005 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 10.9, 10.10: a for-loop parameter's subtype is its
-- locally static discrete range; without OTHERS the choices cover every
-- value of it (3 is not covered). nvc 1.23.1: "missing choice for element 3
-- of type INTEGER range 0 to 3"; Vivado xsim 2025.2.1 accepts it (no check).
entity bf_case_loop_parameter_missing_value is
end entity;

architecture a of bf_case_loop_parameter_missing_value is
begin
  process
    constant C_LAST : natural := 3;
    variable n : natural := 0;
  begin
    for i in 0 to C_LAST loop
      case i is
        when 0 to 2 => n := n + 1;
      end case;
    end loop;
    wait;
  end process;
end architecture;
