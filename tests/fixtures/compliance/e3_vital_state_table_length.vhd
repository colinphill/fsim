-- fsim: top=e3_vital_state_table_length(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 13.4 (VITAL_Primitives body, VitalStateTable): a
-- PreviousDataIn shorter than DataIn is a RUN-TIME error: VitalError(ErrVctLng)
-- reports ERROR "VitalStateTable: Vector (array) lengths not equal.
-- PreviousDataIn<DataIn", Result becomes all 'X' and PreviousDataIn is left as
-- it was. A PreviousDataIn as long as DataIn reports nothing. The run prints
-- exactly the ERROR report of e3_vital_state_table_length.expected-errors and
-- then PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e3_vital_state_table_length is
end entity;

architecture t of e3_vital_state_table_length is
begin
  process
    variable ok : boolean := true;
    variable q : std_logic := '0';
    variable short : std_logic_vector(0 to 0) := "0";
    variable full : std_logic_vector(0 to 1) := "00";
  begin
    -- two DataIn columns, one PreviousDataIn element: ErrVctLng
    VitalStateTable(Result => q, PreviousDataIn => short,
        StateTable => (('-', '-', '-', '1'), ('1', '1', '-', '0')), DataIn => "11");
    if q /= 'X' then ok := false; assert false report "e3-state: short got " & std_ulogic'image(q) severity error; end if;
    if short /= "0" then ok := false; assert false report "e3-state: short previous changed" severity error; end if;
    -- as long as DataIn: evaluated, no report (the first row matches: '1')
    VitalStateTable(Result => q, PreviousDataIn => full,
        StateTable => (('-', '-', '-', '1'), ('1', '1', '-', '0')), DataIn => "11");
    if q /= '1' then ok := false; assert false report "e3-state: full got " & std_ulogic'image(q) severity error; end if;
    assert ok report "e3-state: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
