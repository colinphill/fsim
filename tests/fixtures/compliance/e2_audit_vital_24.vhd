-- fsim: top=e2_audit_vital_24(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Item 8 of the A6 audit: a VitalTruthTableType(0 to n, 0 to m) named constant and `td := VitalTimingDataInit;` must
-- elaborate (no stored_subtype_type_identity internal error). IEEE 1076.4-2000 13.4 (VitalTruthTable :24060-24112;
-- TruthTableMatch :18240-18250): DataIn "11" matches row 0 (output '1'); "10" matches row 1 ('-' inputs match all:
-- output '0'); VitalTimingDataInit is the record default of 13.2.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_24 is
end entity;

architecture t of e2_audit_vital_24 is
  constant TT : VitalTruthTableType(0 to 1, 0 to 2) := (('1', '1', '1'), ('-', '-', '0'));
begin
  process
    variable ok : boolean := true;
    variable td : VitalTimingDataType;
    variable r : std_logic;
  begin
    td := VitalTimingDataInit;
    r := VitalTruthTable(TT, "11");
    if r /= '1' then ok := false; assert false report "vital-24: TT(11) got " & std_ulogic'image(r) severity error; end if;
    r := VitalTruthTable(TT, "10");
    if r /= '0' then ok := false; assert false report "vital-24: TT(10) got " & std_ulogic'image(r) severity error; end if;
    r := VitalTruthTable(TT, "0X");
    if r /= '0' then ok := false; assert false report "vital-24: TT(0X) got " & std_ulogic'image(r) severity error; end if;
    assert ok report "vital-24: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
