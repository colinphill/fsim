-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 3.1, 4.2 (2019 5.2.1, 6.3): the locally static range
-- constraint 0 to 7 of a process variable is not compatible with POSITIVE
-- (1 to INTEGER'HIGH): 0 does not belong to it.
entity vhdl_object_range_process_variable is
end entity;

architecture sim of vhdl_object_range_process_variable is
begin
  p : process is
    variable v : positive range 0 to 7;
  begin
    v := 2;
    wait;
  end process;
end architecture;
