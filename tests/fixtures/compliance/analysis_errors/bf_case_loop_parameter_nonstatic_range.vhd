-- fsim-expect: FSIM-ELAB-VHDLCASE-005 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 10.9, 10.10: a for-loop parameter whose range is not
-- locally static (a generic bound) has a subtype that is not locally
-- static; without OTHERS the choices then cover every value of its type.
entity bf_case_loop_parameter_nonstatic_range is
  generic (G : natural := 2);
end entity;

architecture a of bf_case_loop_parameter_nonstatic_range is
begin
  process
    variable n : natural := 0;
  begin
    for i in 0 to G - 1 loop
      case i is
        when 0 => n := n + 1;
        when 1 => n := n + 2;
      end case;
    end loop;
    wait;
  end process;
end architecture;
