-- fsim-expect: FSIM-VHDL-NAME-009 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 8.3: a suffix selecting from an object names an element of
-- its record type; an array object has no elements a suffix selects.
entity k5_array_object_selected is
end entity;

architecture a of k5_array_object_selected is
begin
  process
    type flags is array (1 to 2) of boolean;
    variable f : flags;
    variable b : boolean;
  begin
    b := f.first;
    wait;
  end process;
end architecture;
