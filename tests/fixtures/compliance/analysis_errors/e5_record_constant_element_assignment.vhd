-- fsim-expect: FSIM-ELAB-VHASSIGN-003 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1: the target of a variable assignment denotes a
-- variable; an element of a record constant, declared here and in a
-- package (an expanded name prefix), does not.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-2977).
package e5_record_constant_element_assignment_types is
  type rec is record
    f : integer;
  end record;
  constant c : rec := (f => 1);
end package;

entity e5_record_constant_element_assignment is
end entity;

architecture a of e5_record_constant_element_assignment is
  constant r : work.e5_record_constant_element_assignment_types.rec := (f => 1);
begin
  process
  begin
    r.f := 2;
    work.e5_record_constant_element_assignment_types.c.f := 2;
    wait;
  end process;
end architecture;
