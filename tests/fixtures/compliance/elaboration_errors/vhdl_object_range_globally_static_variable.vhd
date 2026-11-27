-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 top=vhdl_object_range_globally_static_variable std=1993
-- fsim-expect-text: derived VHDL integer subtype constraint lies outside its resolved base subtype range
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 3.1, 4.2 (2019 5.2.1, 6.3): the range constraint of a
-- subtype indication is compatible with the subtype its type mark denotes,
-- checked when the subtype indication is elaborated. Here the upper bound
-- reads a constant whose value is a function result (globally static, not
-- locally static, 7.4.2), so analysis accepts the unit; at elaboration the
-- constraint 0 to 7 of the process variable is not compatible with POSITIVE (1 to
-- INTEGER'HIGH): 0 does not belong to it. Expected values from the LRM; not
-- verified on a commercial simulator.
entity vhdl_object_range_globally_static_variable is
end entity;

architecture sim of vhdl_object_range_globally_static_variable is
  function to_max(a, b : integer) return integer is
  begin
    if a >= b then
      return a;
    end if;
    return b;
  end function;

  constant count : positive := to_max(7, 8);
begin
  p : process is
    variable section : positive range 0 to count - 1;
  begin
    section := 2;
    wait;
  end process;
end architecture;
