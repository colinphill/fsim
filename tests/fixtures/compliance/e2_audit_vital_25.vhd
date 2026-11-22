-- fsim: top=e2_audit_vital_25(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076.4-2000 13.4: an output column symbol that TruthTableOutMap / StateTableOutMap maps to '-' ('B' in a truth
-- table, 'B' or an edge symbol in a state table; :18245-18249) is a RUN-TIME error of the matched row, not a compile
-- error: TruthOutputX01Z / StateOutputX01Z (:18909-18968) report ErrOutSym, severity ERROR, "VitalTruthTable: Illegal
-- symbol in the output portion of a Truth/State table.B" (resp. VitalStateTable), and the result is all 'X'
-- (:24072-24085, :19062-19070). The run therefore prints exactly the two ERROR assertions named above (one per
-- matched evaluation) and then PASS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;
use ieee.vital_primitives.all;

entity e2_audit_vital_25 is
end entity;

architecture t of e2_audit_vital_25 is
  constant TB : VitalTruthTableType(0 to 1, 0 to 1) := (('1', 'B'), ('0', '1'));
begin
  process
    variable ok : boolean := true;
    variable r : std_logic;
    variable prev : std_logic_vector(0 to 0) := "0";
    variable q : std_logic := '0';
  begin
    -- row 0 matches input '1' and its output is 'B': ErrOutSym, result 'X'
    r := VitalTruthTable(TB, "1");
    if r /= 'X' then ok := false; assert false report "vital-25: truth 'B' got " & std_ulogic'image(r) severity error; end if;
    -- a row that does not hit the bad column is unaffected: input '0' matches row 1 -> '1'
    r := VitalTruthTable(TB, "0");
    if r /= '1' then ok := false; assert false report "vital-25: truth row 1 got " & std_ulogic'image(r) severity error; end if;
    -- state table: rising edge row with the edge symbol '/' in the output column: ErrOutSym, result 'X'
    VitalStateTable(Result => q, PreviousDataIn => prev, StateTable => (('/', '-', '/'), ('-', '-', '0')), DataIn => "1");
    if q /= 'X' then ok := false; assert false report "vital-25: state '/' got " & std_ulogic'image(q) severity error; end if;
    assert ok report "vital-25: FAIL" severity error;
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;
