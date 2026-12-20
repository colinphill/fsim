-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 top=vhdl_object_range_globally_static_constant std=1993
-- fsim-expect-text: derived VHDL integer subtype constraint lies outside its resolved base subtype range
-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 top=vhdl_object_range_globally_static_signal std=1993
-- fsim-expect-text: derived VHDL integer subtype constraint lies outside its resolved base subtype range
-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 top=vhdl_object_range_globally_static_variable std=1993
-- fsim-expect-text: derived VHDL integer subtype constraint lies outside its resolved base subtype range
-- fsim-expect: FSIM-ELAB-VITAL-012 top=vital_shared_variable_violation std=1993
-- fsim-expect-text: requires a writable variable of the expected type
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 4 elaboration error designs, each its own case (run_elaboration_error.cmake).

-- ==== vhdl_object_range_globally_static_constant ====
-- IEEE 1076-1993 3.1, 4.2 (2019 5.2.1, 6.3): the range constraint of a
-- subtype indication is compatible with the subtype its type mark denotes,
-- checked when the subtype indication is elaborated. Here the upper bound
-- reads a constant whose value is a function result (globally static, not
-- locally static, 7.4.2), so analysis accepts the unit; at elaboration the
-- constraint 0 to 7 of the generate constant is not compatible with POSITIVE (1 to
-- INTEGER'HIGH): 0 does not belong to it. Expected values from the LRM; not
-- verified on a commercial simulator.
entity vhdl_object_range_globally_static_constant is
end entity;

architecture sim of vhdl_object_range_globally_static_constant is
  function to_max(a, b : integer) return integer is
  begin
    if a >= b then
      return a;
    end if;
    return b;
  end function;

  constant count : positive := to_max(7, 8);
begin
  g : if true generate
    constant section : positive range 0 to count - 1 := 2;
  begin
  end generate;
end architecture;

-- ==== vhdl_object_range_globally_static_signal ====
-- IEEE 1076-1993 3.1, 4.2 (2019 5.2.1, 6.3): the range constraint of a
-- subtype indication is compatible with the subtype its type mark denotes,
-- checked when the subtype indication is elaborated. Here the upper bound
-- reads a constant whose value is a function result (globally static, not
-- locally static, 7.4.2), so analysis accepts the unit; at elaboration the
-- constraint 0 to 7 of the block signal is not compatible with POSITIVE (1 to
-- INTEGER'HIGH): 0 does not belong to it. Expected values from the LRM; not
-- verified on a commercial simulator.
entity vhdl_object_range_globally_static_signal is
end entity;

architecture sim of vhdl_object_range_globally_static_signal is
  function to_max(a, b : integer) return integer is
  begin
    if a >= b then
      return a;
    end if;
    return b;
  end function;

  constant count : positive := to_max(7, 8);
begin
  b : block is
    signal section : positive range 0 to count - 1;
  begin
  end block;
end architecture;

-- ==== vhdl_object_range_globally_static_variable ====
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

-- ==== vital_shared_variable_violation ====
-- IEEE 1076-1993 4.3.1.3, 1076.4-2000 8.2: a VHDL-93 shared variable is a
-- legal actual of VitalPeriodPulseCheck's variable formal Violation; the
-- native timing-check lowering writes only process variables, so it reports
-- FSIM-ELAB-VITAL-012 (documented implementation limit).
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity vital_shared_variable_violation is
end entity;

architecture a of vital_shared_variable_violation is
    signal test_signal : std_logic := '0';
    shared variable violation : std_logic := '0';
begin
    checker : process (test_signal)
        variable timing_data : VitalPeriodDataType := VitalPeriodDataInit;
    begin
        VitalPeriodPulseCheck(Violation => violation, PeriodData => timing_data,
            TestSignal => test_signal);
    end process;
end architecture;
