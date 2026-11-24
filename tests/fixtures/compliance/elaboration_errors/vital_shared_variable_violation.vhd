-- fsim-expect: FSIM-ELAB-VITAL-012 top=vital_shared_variable_violation std=1993
-- fsim-expect-text: requires a writable variable of the expected type
-- SPDX-License-Identifier: Apache-2.0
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
